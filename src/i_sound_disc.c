/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * doomgeneric's sound and music modules for the DISC: sound effects and OPL music mixed into
 * disc_audio's 48 kHz stereo stream by a thread of their own. The music is Chocolate Doom's
 * OPL player (third_party/chocolate-doom) with Nuked OPL3, rendered by src/opl_disc.c in the
 * same thread, so it needs the effects' output: no output, no music.
 *
 * Doom's effects are DMX lumps: 8-bit unsigned mono, usually 11025 Hz, with 16 padding bytes
 * at each end. Each channel steps through its sample in 16.16 fixed point with linear
 * interpolation; everything is integer arithmetic, which the soft-float player needs.
 * If the output fails, the thread goes on as the music's silent clock (mixer_thread).
 *
 * `-wavout <file>` writes the stream to a WAV file instead of the PCM (scripts/smoke.sh).
 * `-sfxgain <0..100>` scales the effects (default 50). `-musicgain <0..400>` scales the music
 * (default 100, where the OPL's full scale is the output's; the OPL is quiet, so this sits
 * about 6 dB under the effects). Doom's own menu volumes act within both.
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
#include "opl.h"
#include "opl_disc.h"
#include "m_argv.h"
#include "w_wad.h"
#include "z_zone.h"

#define CHANNELS 16 /* Doom asks for snd_channels (8) */
#define FULL (1 << 23) /* one channel at full volume, before the shift to S32 */
#define STATS_PERIODS 250 /* 10 s of output between mixer stats lines */
#define MUSIC_GAIN 100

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
    uint64_t position; /* 16.16: 64 bits, as a sample can be longer than 65536 */
    int left, right; /* 0..254 */
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct channel channels[CHANNELS];
static struct disc_audio *output;
static pthread_t mixer;
static _Atomic int running, finished; /* the game thread and the mixer thread both read them */
static int use_prefix, gain = 50, music_gain = MUSIC_GAIN, attenuation = -1;
static int32_t mix_buffer[2 * DISC_AUDIO_PERIOD];
static int32_t accumulator[2 * DISC_AUDIO_PERIOD];
static int16_t music_buffer[2 * DISC_AUDIO_PERIOD];

int disc_sound_mixing(void)
{
    return running && !finished;
}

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
            uint32_t i = (uint32_t)(ch->position >> 16);
            if (i + 1 >= s->length) {
                ch->sample = NULL;
                break;
            }
            int a = (s->data[i] - 128) * 256, b = (s->data[i + 1] - 128) * 256;
            int v = a + (((b - a) * (int)((ch->position >> 8) & 0xff)) >> 8);
            acc[0] += v * ch->left;
            acc[1] += v * ch->right;
            ch->position += s->step;
        }
    }
    pthread_mutex_unlock(&lock);
    /* An OPL sample of 32767 is full scale: FULL is 32768 << 8. */
    int music = disc_opl_render(music_buffer, frames), music_scale = 256 * music_gain / 100;
    for (unsigned i = 0; i < 2 * frames; i++) {
        int32_t v = accumulator[i] / 100 * gain;
        if (music)
            v += music_buffer[i] * music_scale;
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
            printf("sound: the output failed; effects and music go silent\n");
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
    /* No output: the music's clock still runs, silently, so whatever waits for one of its
       callbacks (OPL_Delay, while the music starts) returns; the effects end at once. */
    while (running) {
        pthread_mutex_lock(&lock);
        for (int c = 0; c < CHANNELS; c++)
            channels[c].sample = NULL;
        pthread_mutex_unlock(&lock);
        disc_opl_tick(DISC_AUDIO_PERIOD);
        nanosleep(&(struct timespec){0, DISC_AUDIO_PERIOD * 1000000000ll / DISC_AUDIO_RATE}, NULL);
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
    p = M_CheckParmWithArgs("-musicgain", 1);
    if (p > 0)
        music_gain = atoi(myargv[p + 1]);
    music_gain = music_gain < 0 ? 0 : music_gain > 400 ? 400 : music_gain;
    p = M_CheckParmWithArgs("-dacatt", 1);
    if (p > 0)
        attenuation = atoi(myargv[p + 1]);
    use_prefix = use_sfx_prefix;
    output = disc_audio_open(wav, attenuation);
    if (!output) {
        printf("sound: no output, no effects\n");
        return false;
    }
    finished = 0;
    running = 1;
    if (pthread_create(&mixer, NULL, mixer_thread, NULL) != 0) {
        printf("sound: no mixer thread\n");
        running = 0; /* or the music would wait for it */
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

/* ---- music: Chocolate Doom's OPL player, rendered in mix() ---- */

/* doomgeneric calls its music module whether or not Init succeeded, so every entry checks.
   Chocolate Doom's `music_opl_module` goes by this name here (src/compat/choco3.h).
   An entry that writes the chip's registers holds OPL_Lock for the whole operation: a
   register write is two port writes, and the mixer must not render between them. Not Init,
   whose OPL_Delay waits for the mixer, and not Playing, which the game asks every tic. */
extern const music_module_t disc_music_opl_module;
#define music_opl_module disc_music_opl_module
static boolean music_on;

static boolean MusicInit(void)
{
    music_on = music_opl_module.Init();
    if (music_on)
        printf("music: OPL at %d Hz, gain %d%%\n", DISC_AUDIO_RATE, music_gain);
    else
        printf("music: none\n");
    return music_on;
}

static void MusicShutdown(void)
{
    if (music_on)
        music_opl_module.Shutdown();
    music_on = false;
}

static void MusicVolume(int volume)
{
    if (music_on) {
        OPL_Lock();
        music_opl_module.SetMusicVolume(volume);
        OPL_Unlock();
    }
}

static void MusicPause(void)
{
    if (music_on) {
        OPL_Lock();
        music_opl_module.PauseMusic();
        OPL_Unlock();
    }
}

static void MusicResume(void)
{
    if (music_on) {
        OPL_Lock();
        music_opl_module.ResumeMusic();
        OPL_Unlock();
    }
}

static void *MusicRegister(void *data, int length)
{
    return music_on ? music_opl_module.RegisterSong(data, length) : NULL;
}

static void MusicUnregister(void *handle)
{
    if (music_on)
        music_opl_module.UnRegisterSong(handle);
}

static void MusicPlay(void *handle, boolean looping)
{
    if (music_on) {
        OPL_Lock();
        music_opl_module.PlaySong(handle, looping);
        OPL_Unlock();
    }
}

static void MusicStop(void)
{
    if (music_on) {
        OPL_Lock();
        music_opl_module.StopSong();
        OPL_Unlock();
    }
}

static boolean MusicPlaying(void)
{
    return music_on && music_opl_module.MusicIsPlaying();
}

static snddevice_t music_devices[] = {SNDDEVICE_ADLIB, SNDDEVICE_SB};

music_module_t DG_music_module = {
    music_devices, sizeof music_devices / sizeof *music_devices, MusicInit, MusicShutdown, MusicVolume,
    MusicPause, MusicResume, MusicRegister, MusicUnregister, MusicPlay, MusicStop, MusicPlaying, NULL,
};
