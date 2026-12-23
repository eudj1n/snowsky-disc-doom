/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * src/i_sound_disc.c and src/opl_disc.c: the effects' mixer, its thread and the OPL driver,
 * with the output, the WAD and the OPL3 synthesizer replaced by stubs. Chocolate Doom's
 * opl.c and opl_queue.c are the real ones (HOST_OBJ_sound in the Makefile).
 */
#include <pthread.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* Init's thread start, made to fail on request. pthread.h is already in, so only the call
   in the source is renamed. */
static int test_pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
#define pthread_create test_pthread_create
#include "../../src/i_sound_disc.c"
#undef pthread_create
#include "../../src/opl_disc.c"
#include "test.h"

static int fail_thread;

static int test_pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*start)(void *), void *arg)
{
    if (fail_thread)
        return 11; /* EAGAIN */
    return pthread_create(thread, attr, start, arg);
}

static void sleep_ms(int ms)
{
    nanosleep(&(struct timespec){ms / 1000, (ms % 1000) * 1000000l}, NULL);
}

/* ---- stubs: the program's arguments and the WAD ---- */

char **myargv;
int myargc;

int M_CheckParmWithArgs(char *check, int num_args)
{
    (void)check;
    (void)num_args;
    return 0;
}

#define LUMPS 4
static uint8_t *lumps[LUMPS];
static int lump_lengths[LUMPS];

void *W_CacheLumpNum(int lump, int tag)
{
    (void)tag;
    return lumps[lump];
}

int W_LumpLength(unsigned int lump)
{
    return lump_lengths[lump];
}

int W_CheckNumForName(char *name)
{
    (void)name;
    return -1;
}

/* A DMX lump of `samples` after the padding: a ramp through every byte value, so the
   samples below 128 are mixed too. */
static int make_lump(int lump, unsigned rate, uint32_t samples)
{
    uint32_t n = samples + 32;
    free(lumps[lump]);
    uint8_t *d = lumps[lump] = malloc(8 + n);
    d[0] = 3, d[1] = 0, d[2] = rate & 0xff, d[3] = rate >> 8;
    d[4] = n & 0xff, d[5] = n >> 8 & 0xff, d[6] = n >> 16 & 0xff, d[7] = n >> 24;
    for (uint32_t i = 0; i < n; i++)
        d[8 + i] = (uint8_t)i;
    lump_lengths[lump] = (int)(8 + n);
    return lump;
}

/* ---- stubs: the output ---- */

enum output_mode { OUTPUT_OK, OUTPUT_FAILS };
static _Atomic int output_mode;
static char output_handle;

struct disc_audio *disc_audio_open(const char *wav_path, int attenuation)
{
    (void)wav_path;
    (void)attenuation;
    return (struct disc_audio *)&output_handle;
}

/* A period of 40 ms of sound takes 1 ms here. */
int disc_audio_write(struct disc_audio *audio, const int32_t *frames, unsigned count)
{
    (void)audio;
    (void)frames;
    (void)count;
    if (output_mode == OUTPUT_FAILS)
        return -1;
    sleep_ms(1);
    return 0;
}

void disc_audio_close(struct disc_audio *audio)
{
    (void)audio;
}

/* ---- stubs: the synthesizer, which records the register writes ---- */

static pthread_mutex_t writes_lock = PTHREAD_MUTEX_INITIALIZER;
static struct { unsigned reg, value; } writes[64];
static int n_writes;

void OPL3_Reset(opl3_chip *c, Bit32u samplerate)
{
    (void)c;
    (void)samplerate;
}

void OPL3_WriteRegBuffered(opl3_chip *c, Bit16u reg, Bit8u v)
{
    (void)c;
    pthread_mutex_lock(&writes_lock);
    if (n_writes < 64) {
        writes[n_writes].reg = reg;
        writes[n_writes++].value = v;
    }
    pthread_mutex_unlock(&writes_lock);
}

void OPL3_GenerateStream(opl3_chip *c, Bit16s *out, Bit32u frames)
{
    (void)c;
    memset(out, 0, sizeof(Bit16s) * 2 * frames);
}

/* ---- the music module: only what reaches the chip ---- */

static void (*volume_hook)(void);

static boolean fake_music_init(void)
{
    return OPL_Init(0x388) != OPL_INIT_NONE;
}

static void fake_music_shutdown(void)
{
    OPL_Shutdown();
}

static void fake_set_volume(int volume)
{
    (void)volume;
    if (volume_hook)
        volume_hook();
}

const music_module_t disc_music_opl_module = {
    .Init = fake_music_init, .Shutdown = fake_music_shutdown, .SetMusicVolume = fake_set_volume,
};

/* ---- the effects' mixer ---- */

static sfxinfo_t sfx;

/* Frames that `samples` at `rate` play for: mix() one frame at a time until the channel
   frees itself, at most `limit` frames. */
static uint64_t frames_played(unsigned rate, uint32_t samples, uint64_t limit)
{
    memset(&sfx, 0, sizeof sfx);
    sfx.lumpnum = make_lump(0, rate, samples);
    if (StartSound(&sfx, 0, 127, 128) != 0)
        return 0;
    uint64_t frames = 0;
    while (channels[0].sample && frames <= limit) {
        mix(1);
        frames++;
    }
    free(sfx.driver_data);
    return frames - 1; /* the last call found the end and played nothing */
}

/* What the 16.16 stepping plays: up to the frame whose index reaches the last sample. */
static uint64_t expected_frames(unsigned rate, uint32_t samples)
{
    uint64_t step = ((uint64_t)rate << 16) / DISC_AUDIO_RATE;
    return (((uint64_t)(samples - 1) << 16) + step - 1) / step;
}

static void effects_end_at_the_64k_boundary(void)
{
    /* At 48 000 Hz a step is one sample: each plays its length less one frame. */
    for (uint32_t samples = 65534; samples <= 65538; samples++)
        CHECK_EQ(frames_played(48000, samples, 200000), samples - 1);
}

static void freedoom_long_effects_end(void)
{
    /* Freedoom 0.13.0's effects over 65 536 samples, after the padding. */
    static const struct { const char *name; unsigned rate; uint32_t samples; } effects[] = {
        {"DSBRSSIT", 44100, 110448}, {"DSBOSSIT", 22050, 154318}, {"DSBOSPN", 22050, 78983},
        {"DSBOSDTH", 22050, 78567}, {"DSBOSPIT", 22050, 78199}, {"DSSKEACT", 22050, 67040},
    };
    for (unsigned e = 0; e < sizeof effects / sizeof *effects; e++) {
        uint64_t want = expected_frames(effects[e].rate, effects[e].samples);
        uint64_t got = frames_played(effects[e].rate, effects[e].samples, 2 * want);
        if (got != want)
            fprintf(stderr, "  %s\n", effects[e].name);
        CHECK_EQ(got, want);
    }
}

static void a_short_effect_ends(void)
{
    CHECK_EQ(frames_played(11025, 1000, 100000), expected_frames(11025, 1000));
}

/* ---- the OPL driver, driven by hand (no mixer thread) ---- */

static _Atomic int callback_ran;

static void count_callback(void *data)
{
    (void)data;
    callback_ran++;
}

static void render_ms(unsigned ms)
{
    static int16_t out[2 * 48 * 1000];
    disc_opl_render(out, 48 * ms);
}

static void a_tempo_change_after_a_pause_keeps_the_time_left(void)
{
    running = 1; /* disc_init asks for a mixer */
    finished = 0;
    CHECK(opl_sdl_driver.init_func(0x388));
    callback_ran = 0;
    opl_sdl_driver.set_callback_func(200000, count_callback, NULL);
    render_ms(100);
    opl_sdl_driver.set_paused_func(1);
    render_ms(50);
    opl_sdl_driver.set_paused_func(0);
    opl_sdl_driver.adjust_callbacks_func(2.0f); /* twice the tempo: 100 ms left becomes 50 */
    render_ms(49);
    CHECK_EQ(callback_ran, 0);
    render_ms(2);
    CHECK_EQ(callback_ran, 1);
    opl_sdl_driver.shutdown_func();
    running = 0;
}

static void a_tempo_change_without_a_pause(void)
{
    running = 1;
    finished = 0;
    CHECK(opl_sdl_driver.init_func(0x388));
    callback_ran = 0;
    opl_sdl_driver.set_callback_func(200000, count_callback, NULL);
    render_ms(100);
    opl_sdl_driver.adjust_callbacks_func(0.5f); /* half the tempo: 100 ms left becomes 200 */
    render_ms(199);
    CHECK_EQ(callback_ran, 0);
    render_ms(2);
    CHECK_EQ(callback_ran, 1);
    opl_sdl_driver.shutdown_func();
    running = 0;
}

/* ---- the mixer thread ---- */

/* Runs fn on a thread and waits up to `ms` for it: a wait that never ends fails the test
   and ends the program, as nothing can stop that thread. */
struct bounded { boolean (*fn)(void); _Atomic int done; boolean result; };

static void *run_bounded(void *arg)
{
    struct bounded *b = arg;
    b->result = b->fn();
    b->done = 1;
    return NULL;
}

static boolean within(boolean (*fn)(void), int ms)
{
    struct bounded b = {fn, 0, false};
    pthread_t t;
    pthread_create(&t, NULL, run_bounded, &b);
    for (int waited = 0; !b.done && waited < ms; waited += 5)
        sleep_ms(5);
    if (!b.done) {
        fprintf(stderr, "%s: still waiting after %d ms\n", test_name, ms);
        test_failures++;
        exit(test_report("test_sound"));
    }
    pthread_join(t, NULL);
    return b.result;
}

static void a_failed_thread_start_leaves_no_mixer(void)
{
    fail_thread = 1;
    CHECK(!Init(false));
    fail_thread = 0;
    CHECK_EQ(disc_sound_mixing(), 0);
    CHECK(!within(MusicInit, 2000)); /* no OPL, and no wait for one */
}

/* The interleaving: the game thread selects register 0x40; a callback due at once would
   select 0x41 and write it; then the game thread writes 0x40's value. */
static void write_41(void *data)
{
    (void)data;
    OPL_WriteRegister(0x41, 0x11);
    callback_ran++;
}

static void interleaved_volume_change(void)
{
    OPL_WritePort(OPL_REGISTER_PORT, 0x40);
    OPL_SetCallback(0, write_41, NULL);
    sleep_ms(50); /* about 50 periods of the mixer, had it the chip */
    OPL_WritePort(OPL_DATA_PORT, 0x22);
}

static void a_music_entry_holds_the_chip(void)
{
    output_mode = OUTPUT_OK;
    CHECK(Init(false));
    CHECK(within(MusicInit, 2000));
    pthread_mutex_lock(&writes_lock);
    n_writes = 0;
    pthread_mutex_unlock(&writes_lock);
    callback_ran = 0;
    volume_hook = interleaved_volume_change;
    MusicVolume(100);
    volume_hook = NULL;
    for (int waited = 0; !callback_ran && waited < 1000; waited += 5)
        sleep_ms(5);
    CHECK_EQ(callback_ran, 1);
    pthread_mutex_lock(&writes_lock);
    CHECK_EQ(n_writes, 2);
    CHECK_EQ(writes[0].reg, 0x40);
    CHECK_EQ(writes[0].value, 0x22);
    CHECK_EQ(writes[1].reg, 0x41);
    CHECK_EQ(writes[1].value, 0x11);
    pthread_mutex_unlock(&writes_lock);
    MusicShutdown();
    Shutdown();
    CHECK(finished);
}

static void a_failed_output_keeps_the_music_clock(void)
{
    output_mode = OUTPUT_FAILS;
    CHECK(Init(false));
    sleep_ms(100); /* the first write has failed */
    CHECK_EQ(disc_sound_mixing(), 1);

    memset(&sfx, 0, sizeof sfx);
    sfx.lumpnum = make_lump(0, 11025, 100000);
    CHECK_EQ(StartSound(&sfx, 0, 127, 128), 0);
    for (int waited = 0; SoundIsPlaying(0) && waited < 1000; waited += 5)
        sleep_ms(5);
    CHECK(!SoundIsPlaying(0)); /* silent effects end */

    CHECK(within(MusicInit, 2000)); /* its detection waits on the clock */
    callback_ran = 0;
    OPL_SetCallback(100000, count_callback, NULL);
    for (int waited = 0; !callback_ran && waited < 1000; waited += 5)
        sleep_ms(5);
    CHECK_EQ(callback_ran, 1);
    MusicShutdown();
    Shutdown();
    CHECK(finished);
    free(sfx.driver_data);
    output_mode = OUTPUT_OK;
}

int main(void)
{
    RUN(a_short_effect_ends);
    RUN(effects_end_at_the_64k_boundary);
    RUN(freedoom_long_effects_end);
    RUN(a_tempo_change_after_a_pause_keeps_the_time_left);
    RUN(a_tempo_change_without_a_pause);
    RUN(a_failed_thread_start_leaves_no_mixer);
    RUN(a_music_entry_holds_the_chip);
    RUN(a_failed_output_keeps_the_music_clock);
    return test_report("test_sound");
}
