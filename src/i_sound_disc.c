/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * doomgeneric's sound module for the DISC: sound effects mixed into disc_audio's 48 kHz
 * stereo stream by a thread of their own. Music is not played yet (a module that does
 * nothing).
 *
 * Doom's effects are DMX lumps: 8-bit unsigned mono, usually 11025 Hz, with 16 padding bytes
 * at each end. Each channel steps through its sample in 16.16 fixed point with linear
 * interpolation; everything is integer arithmetic, which the soft-float player needs.
 *
 * `-wavout <file>` writes the stream to a WAV file instead of the PCM (scripts/smoke.sh).
 * `-sfxgain <0..100>` scales the whole mix (default 50).
 * `-dacatt <0..255>` is the DACs' attenuation in `self` mode, 0.5 dB a step (default 72,
 * -36 dB, as stock's supervisor sets for `managed` apps). Lower is louder.
 */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "disc_audio.h"
#include "i_sound.h"
#include "m_argv.h"
#include "w_wad.h"
#include "z_zone.h"

#define CHANNELS 16 /* Doom asks for snd_channels (8) */
#define FULL (1 << 23) /* one channel at full volume, before the shift to S32 */
#define STATS_PERIODS 250 /* 10 s of output between mixer stats lines */

/* i_sound.c binds these when FEATURE_SOUND is set (they belong to SDL's module). */
int use_libsamplerate = 0;
float libsamplerate_scale = 0.65f;

struct sample {
    const uint8_t *data;
    uint32_t length; /* samples */
    uint32_t step; /* 16.16, per output frame */
};

struct channel {
    const struct sample *sample;
    uint32_t position; /* 16.16 */
    int left, right; /* 0..254 */
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct channel channels[CHANNELS];
static struct disc_audio *output;
static pthread_t mixer;
static volatile int running, finished;
static int use_prefix, gain = 50, attenuation = -1;
static int32_t mix_buffer[2 * DISC_AUDIO_PERIOD];
static int32_t accumulator[2 * DISC_AUDIO_PERIOD];

/* Returns how many channels played in this period. */
static unsigned mix(unsigned frames)
{
    unsigned active = 0;
    memset(accumulator, 0, sizeof(int32_t) * 2 * frames);
    pthread_mutex_lock(&lock);
    for (int c = 0; c < CHANNELS; c++) {
        struct channel *ch = &channels[c];
        const struct sample *s = ch->sample;
        if (!s)
            continue;
        active++;
        int32_t *acc = accumulator;
        for (unsigned f = 0; f < frames; f++, acc += 2) {
            uint32_t i = ch->position >> 16;
            if (i + 1 >= s->length) {
                ch->sample = NULL;
                break;
            }
            int a = (s->data[i] - 128) << 8, b = (s->data[i + 1] - 128) << 8;
            int v = a + (((b - a) * (int)((ch->position >> 8) & 0xff)) >> 8);
            acc[0] += v * ch->left;
            acc[1] += v * ch->right;
            ch->position += s->step;
        }
    }
    pthread_mutex_unlock(&lock);
    for (unsigned i = 0; i < 2 * frames; i++) {
        int32_t v = accumulator[i] / 100 * gain;
        v = v > FULL - 1 ? FULL - 1 : v < -FULL ? -FULL : v;
        mix_buffer[i] = v * 256;
    }
    return active;
}

static uint64_t thread_cpu_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return (uint64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static void *mixer_thread(void *unused)
{
    (void)unused;
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGTERM);
    sigaddset(&signals, SIGINT);
    pthread_sigmask(SIG_BLOCK, &signals, NULL); /* the game thread takes them */
    unsigned periods = 0, busiest = 0;
    uint64_t cpu_since = thread_cpu_us();
    while (running) {
        unsigned active = mix(DISC_AUDIO_PERIOD);
        busiest = active > busiest ? active : busiest;
        if (disc_audio_write(output, mix_buffer, DISC_AUDIO_PERIOD) < 0) {
            printf("sound: the output failed; effects stop\n");
            break;
        }
        if (++periods == STATS_PERIODS) { /* this thread's CPU time against the audio played */
            uint64_t cpu = thread_cpu_us();
            unsigned permille = (cpu - cpu_since) * 1000 / (STATS_PERIODS * 1000000ull * DISC_AUDIO_PERIOD / DISC_AUDIO_RATE);
            printf("sound: mixer cpu %u.%u%%, up to %u channels\n", permille / 10, permille % 10, busiest);
            periods = busiest = 0;
            cpu_since = cpu;
        }
    }
    finished = 1;
    return NULL;
}

/* Parsed on first use, kept with the sfxinfo; the lump stays cached (PU_STATIC). */
static const struct sample *sample_of(sfxinfo_t *sfx)
{
    if (sfx->driver_data)
        return sfx->driver_data;
    if (sfx->lumpnum < 0)
        return NULL;
    const uint8_t *d = W_CacheLumpNum(sfx->lumpnum, PU_STATIC);
    int length = W_LumpLength(sfx->lumpnum);
    if (length < 8 || d[0] != 3 || d[1] != 0) {
        printf("sound: %s is not a DMX sound\n", sfx->name);
        return NULL;
    }
    uint32_t rate = d[2] | d[3] << 8;
    uint32_t n = d[4] | d[5] << 8 | d[6] << 16 | (uint32_t)d[7] << 24;
    if (n > (uint32_t)length - 8)
        n = length - 8;
    struct sample *s = malloc(sizeof *s);
    if (!s || rate == 0)
        return NULL;
    s->data = d + 8;
    s->length = n;
    if (n > 32) { /* DMX skips the padding at both ends */
        s->data += 16;
        s->length -= 32;
    }
    s->step = (uint32_t)(((uint64_t)rate << 16) / DISC_AUDIO_RATE);
    sfx->driver_data = s;
    return s;
}

static void set_params(struct channel *ch, int vol, int sep)
{
    int left = ((254 - sep) * vol) / 127, right = (sep * vol) / 127;
    ch->left = left < 0 ? 0 : left > 254 ? 254 : left;
    ch->right = right < 0 ? 0 : right > 254 ? 254 : right;
}

static boolean Init(boolean use_sfx_prefix)
{
    const char *wav = NULL;
    int p = M_CheckParmWithArgs("-wavout", 1);
    if (p > 0)
        wav = myargv[p + 1];
    p = M_CheckParmWithArgs("-sfxgain", 1);
    if (p > 0)
        gain = atoi(myargv[p + 1]);
    gain = gain < 0 ? 0 : gain > 100 ? 100 : gain;
    p = M_CheckParmWithArgs("-dacatt", 1);
    if (p > 0)
        attenuation = atoi(myargv[p + 1]);
    use_prefix = use_sfx_prefix;
    output = disc_audio_open(wav, attenuation);
    if (!output) {
        printf("sound: no output, no effects\n");
        return false;
    }
    running = 1;
    if (pthread_create(&mixer, NULL, mixer_thread, NULL) != 0) {
        printf("sound: no mixer thread\n");
        disc_audio_close(output);
        output = NULL;
        return false;
    }
    printf("sound: effects at %d Hz, gain %d%%\n", DISC_AUDIO_RATE, gain);
    return true;
}

/* A write ends within a period while the PCM runs. If it does not (a stalled PCM blocks for
   the kernel's 10 s), leave the thread: the process is ending, and the kernel closes it all. */
static void Shutdown(void)
{
    if (!output)
        return;
    running = 0;
    for (int waited = 0; !finished && waited < 300; waited += 10)
        nanosleep(&(struct timespec){0, 10 * 1000000}, NULL);
    if (!finished) {
        printf("sound: the mixer is stuck in a write; leaving the output to the kernel\n");
        return;
    }
    pthread_join(mixer, NULL);
    disc_audio_close(output); /* the PCM, then the DAC */
    output = NULL;
}

static int GetSfxLumpNum(sfxinfo_t *sfx)
{
    char name[9];
    if (sfx->link)
        sfx = sfx->link;
    snprintf(name, sizeof name, use_prefix ? "ds%s" : "%s", sfx->name);
    return W_CheckNumForName(name);
}

static void Update(void)
{
}

static void UpdateSoundParams(int channel, int vol, int sep)
{
    if (channel < 0 || channel >= CHANNELS)
        return;
    pthread_mutex_lock(&lock);
    set_params(&channels[channel], vol, sep);
    pthread_mutex_unlock(&lock);
}

static int StartSound(sfxinfo_t *sfx, int channel, int vol, int sep)
{
    const struct sample *s;
    if (channel < 0 || channel >= CHANNELS || !(s = sample_of(sfx)))
        return -1;
    pthread_mutex_lock(&lock);
    channels[channel].sample = s;
    channels[channel].position = 0;
    set_params(&channels[channel], vol, sep);
    pthread_mutex_unlock(&lock);
    return channel;
}

static void StopSound(int channel)
{
    if (channel < 0 || channel >= CHANNELS)
        return;
    pthread_mutex_lock(&lock);
    channels[channel].sample = NULL;
    pthread_mutex_unlock(&lock);
}

static boolean SoundIsPlaying(int channel)
{
    if (channel < 0 || channel >= CHANNELS)
        return false;
    pthread_mutex_lock(&lock);
    boolean playing = channels[channel].sample != NULL;
    pthread_mutex_unlock(&lock);
    return playing;
}

static void CacheSounds(sfxinfo_t *sounds, int num_sounds)
{
    (void)sounds;
    (void)num_sounds; /* on first use instead */
}

static snddevice_t devices[] = {
    SNDDEVICE_SB, SNDDEVICE_PAS, SNDDEVICE_GUS, SNDDEVICE_WAVEBLASTER, SNDDEVICE_SOUNDCANVAS, SNDDEVICE_AWE32,
};

sound_module_t DG_sound_module = {
    devices, sizeof devices / sizeof *devices, Init, Shutdown, GetSfxLumpNum, Update,
    UpdateSoundParams, StartSound, StopSound, SoundIsPlaying, CacheSounds,
};

/* ---- music: nothing yet ---- */

static boolean MusicInit(void)
{
    return false;
}

static void MusicNothing(void)
{
}

static void MusicVolume(int volume)
{
    (void)volume;
}

static void *MusicRegister(void *data, int length)
{
    (void)data;
    (void)length;
    return NULL;
}

static void MusicUnregister(void *handle)
{
    (void)handle;
}

static void MusicPlay(void *handle, boolean looping)
{
    (void)handle;
    (void)looping;
}

static boolean MusicPlaying(void)
{
    return false;
}

music_module_t DG_music_module = {
    devices, sizeof devices / sizeof *devices, MusicInit, MusicNothing, MusicVolume, MusicNothing,
    MusicNothing, MusicRegister, MusicUnregister, MusicPlay, MusicNothing, MusicPlaying, MusicNothing,
};
