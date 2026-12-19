/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * tonetest: does sound come out of a DISC app? The first audio check on a player, as fbtest
 * is for the screen and input. It plays, at -18 dBFS (and the DACs attenuate by 36 dB, in
 * both modes):
 *   1 s silence, 1 kHz LEFT only 1 s, 0.5 s silence, 1 kHz RIGHT only 1 s, 0.5 s silence,
 *   500 Hz BOTH 1 s, 0.5 s silence
 * and ends. The screen says how it went: blue while starting, green while playing, grey when
 * done, red on a failure (held 3 s). tonetest.log, beside it, has every step, the PCM's
 * parameters and how long each part took by the clock (the device's pace).
 *
 * The audio mode comes from app.json through the supervisor (FIIO_APP_AUDIO_MODE): apps/tonetest
 * is `managed`, apps/tonetest-self is `self` (the app routes and prepares the DACs itself, as
 * src/disc_audio.c does it).
 * On a host, `tonetest out.wav` writes the same sequence to a WAV file instead.
 */
#include <fcntl.h>
#include <linux/fb.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "disc_audio.h"

#define AMPLITUDE 270352173 /* 2^31 at -18 dBFS */
#define TABLE 96 /* one 500 Hz cycle at 48 kHz; 1 kHz takes every other entry */
enum { BLUE = 0x0000ff, GREEN = 0x00c000, GREY = 0x606060, RED = 0xff0000 }; /* red at bit 16 */

static volatile sig_atomic_t stop;
static int32_t table[TABLE];
static int32_t buffer[2 * DISC_AUDIO_PERIOD];

static void on_term(int signal_number)
{
    (void)signal_number;
    stop = 1;
}

/* The whole visible page in one colour: no rotation matters. Ignored on a host. */
static void screen(uint32_t colour)
{
    static uint8_t *fb;
    static struct fb_var_screeninfo var;
    static struct fb_fix_screeninfo fix;
    static int tried;
    if (!tried) {
        tried = 1;
        int fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
        if (fd >= 0 && ioctl(fd, FBIOGET_VSCREENINFO, &var) == 0 && ioctl(fd, FBIOGET_FSCREENINFO, &fix) == 0
            && var.bits_per_pixel == 32) {
            fb = mmap(NULL, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            if (fb == MAP_FAILED)
                fb = NULL;
        }
    }
    if (!fb)
        return;
    for (unsigned y = 0; y < var.yres; y++) {
        uint32_t *row = (uint32_t *)(fb + (size_t)(var.yoffset + y) * fix.line_length);
        for (unsigned x = 0; x < var.xres; x++)
            row[x] = colour;
    }
}

static double seconds(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/* `frames` of a tone (step 2: 1 kHz, 1: 500 Hz; 0: silence) on the left and/or right. */
static int part(struct disc_audio *audio, const char *name, unsigned frames, int step, int left, int right)
{
    static unsigned phase;
    double started = seconds();
    unsigned total = frames;
    while (frames && !stop) {
        unsigned n = frames < DISC_AUDIO_PERIOD ? frames : DISC_AUDIO_PERIOD;
        for (unsigned i = 0; i < n; i++) {
            int32_t v = step ? table[phase] : 0;
            phase = (phase + step) % TABLE;
            buffer[2 * i] = left ? v : 0;
            buffer[2 * i + 1] = right ? v : 0;
        }
        if (disc_audio_write(audio, buffer, n) < 0)
            return -1;
        frames -= n;
    }
    printf("tonetest: %-12s %u frames in %.3f s\n", name, total - frames, seconds() - started);
    return 0;
}

int main(int argc, char **argv)
{
    const char *wav = argc > 1 ? argv[1] : NULL;
    if (!wav) {
        int log = open("tonetest.log", O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        if (log >= 0) {
            dup2(log, 1);
            dup2(log, 2);
            close(log);
        }
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGTERM, on_term);
    signal(SIGINT, on_term);
    for (int i = 0; i < TABLE; i++)
        table[i] = (int32_t)(AMPLITUDE * sin(2 * M_PI * i / TABLE));
    printf("tonetest: start, pid %d\n", (int)getpid());
    screen(BLUE);

    struct disc_audio *audio = disc_audio_open(wav, -1);
    if (!audio) {
        printf("tonetest: no audio output\n");
        screen(RED);
        sleep(3);
        return 1;
    }
    screen(GREEN);
    double started = seconds();
    int failed = part(audio, "silence", DISC_AUDIO_RATE, 0, 1, 1) < 0
              || part(audio, "1kHz left", DISC_AUDIO_RATE, 2, 1, 0) < 0
              || part(audio, "silence", DISC_AUDIO_RATE / 2, 0, 1, 1) < 0
              || part(audio, "1kHz right", DISC_AUDIO_RATE, 2, 0, 1) < 0
              || part(audio, "silence", DISC_AUDIO_RATE / 2, 0, 1, 1) < 0
              || part(audio, "500Hz both", DISC_AUDIO_RATE, 1, 1, 1) < 0
              || part(audio, "silence", DISC_AUDIO_RATE / 2, 0, 1, 1) < 0;
    printf("tonetest: %s after %.3f s (5.5 s of audio)%s\n", failed ? "FAILED" : "done", seconds() - started,
           stop ? ", stopped by a signal" : "");
    disc_audio_close(audio);
    screen(failed ? RED : GREY);
    sleep(failed ? 3 : 1);
    return failed;
}
