/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * See disc_audio.h. The PCM path is a minimal ALSA writer on raw ioctls, as a static musl
 * program cannot use the image's libraries: HW_PARAMS, SW_PARAMS, PREPARE, WRITEI_FRAMES, DROP.
 * None of these carries a time type, so musl's 64-bit time_t does not change their layout on
 * the player's 4.4 kernel; STATUS and SYNC_PTR do, and are not used.
 *
 * Stock's kernel has a stale-DMA-pointer bug: a stopped PCM must not be restarted on the same
 * handle. After an underrun the PCM is therefore closed and opened again (the DAC stays up).
 */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include <sound/asound.h>

#include "disc_audio.h"

#define PCM_DEVICE "/dev/snd/pcmC0D3p" /* card 0, device 3: I2S3 */
#define PERIODS 2

enum backend { PCM, WAV };

struct disc_audio {
    enum backend backend;
    int fd;
    unsigned period, buffer; /* frames, as the driver granted them */
    int dac_prepared;
    /* WAV */
    FILE *wav;
    uint64_t frames_written;
    struct timespec started;
};

static int dac_prepare(void);
static void dac_release(void);

/* ---- hw_params helpers, as tinyalsa fills the structure ---- */

static struct snd_mask *mask(struct snd_pcm_hw_params *p, int param)
{
    return &p->masks[param - SNDRV_PCM_HW_PARAM_FIRST_MASK];
}

static struct snd_interval *interval(struct snd_pcm_hw_params *p, int param)
{
    return &p->intervals[param - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
}

static void hw_any(struct snd_pcm_hw_params *p)
{
    memset(p, 0, sizeof *p);
    for (int n = SNDRV_PCM_HW_PARAM_FIRST_MASK; n <= SNDRV_PCM_HW_PARAM_LAST_MASK; n++) {
        mask(p, n)->bits[0] = ~0u;
        mask(p, n)->bits[1] = ~0u;
    }
    for (int n = SNDRV_PCM_HW_PARAM_FIRST_INTERVAL; n <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL; n++) {
        interval(p, n)->min = 0;
        interval(p, n)->max = ~0u;
    }
    p->rmask = ~0u;
    p->cmask = 0;
    p->info = ~0u;
}

static void hw_set_mask(struct snd_pcm_hw_params *p, int param, unsigned bit)
{
    struct snd_mask *m = mask(p, param);
    memset(m, 0, sizeof *m);
    m->bits[bit >> 5] = 1u << (bit & 31);
}

static void hw_set(struct snd_pcm_hw_params *p, int param, unsigned value)
{
    struct snd_interval *i = interval(p, param);
    i->min = i->max = value;
    i->integer = 1;
}

static unsigned hw_get(struct snd_pcm_hw_params *p, int param)
{
    return interval(p, param)->min;
}

/* ---- the PCM ---- */

static int pcm_open(struct disc_audio *a)
{
    struct snd_pcm_hw_params hw;
    struct snd_pcm_sw_params sw;

    a->fd = open(PCM_DEVICE, O_RDWR | O_CLOEXEC);
    if (a->fd < 0) {
        printf("audio: %s: %s\n", PCM_DEVICE, strerror(errno));
        return -1;
    }
    hw_any(&hw);
    hw_set_mask(&hw, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
    hw_set_mask(&hw, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S32_LE);
    hw_set_mask(&hw, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_SAMPLE_BITS, 32);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_FRAME_BITS, 64);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_CHANNELS, 2);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_RATE, DISC_AUDIO_RATE);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, DISC_AUDIO_PERIOD);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_PERIODS, PERIODS);
    if (ioctl(a->fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hw) < 0) {
        printf("audio: HW_PARAMS (0x%lx): %s\n", (unsigned long)SNDRV_PCM_IOCTL_HW_PARAMS, strerror(errno));
        goto fail;
    }
    a->period = hw_get(&hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE);
    a->buffer = hw_get(&hw, SNDRV_PCM_HW_PARAM_BUFFER_SIZE);
    printf("audio: hw_params rate %u channels %u period %u buffer %u\n", hw_get(&hw, SNDRV_PCM_HW_PARAM_RATE),
           hw_get(&hw, SNDRV_PCM_HW_PARAM_CHANNELS), a->period, a->buffer);

    /* tinyalsa's defaults for this configuration: start half full, stop on an underrun. */
    memset(&sw, 0, sizeof sw);
    sw.tstamp_mode = SNDRV_PCM_TSTAMP_ENABLE;
    sw.period_step = 1;
    sw.avail_min = a->period;
    sw.start_threshold = a->buffer / 2;
    sw.stop_threshold = a->buffer;
    sw.xfer_align = a->period / 2;
    sw.boundary = a->buffer;
    while (sw.boundary * 2 <= INT_MAX - a->buffer)
        sw.boundary *= 2;
    if (ioctl(a->fd, SNDRV_PCM_IOCTL_SW_PARAMS, &sw) < 0) {
        printf("audio: SW_PARAMS (0x%lx): %s\n", (unsigned long)SNDRV_PCM_IOCTL_SW_PARAMS, strerror(errno));
        goto fail;
    }
    if (ioctl(a->fd, SNDRV_PCM_IOCTL_PREPARE) < 0) {
        printf("audio: PREPARE: %s\n", strerror(errno));
        goto fail;
    }
    return 0;
fail:
    close(a->fd);
    a->fd = -1;
    return -1;
}

static void pcm_close(struct disc_audio *a)
{
    if (a->fd >= 0) {
        ioctl(a->fd, SNDRV_PCM_IOCTL_DROP);
        close(a->fd);
        a->fd = -1;
    }
}

static int pcm_write(struct disc_audio *a, const int32_t *frames, unsigned count)
{
    int reopened = 0;
    while (count) {
        struct snd_xferi x = {0, (void *)frames, count};
        if (ioctl(a->fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) < 0) {
            if (errno == EINTR)
                continue;
            printf("audio: WRITEI_FRAMES: %s\n", strerror(errno));
            if (errno != EPIPE || reopened++) /* an underrun: a new handle, once per write */
                return -1;
            pcm_close(a);
            if (pcm_open(a) < 0)
                return -1;
            continue;
        }
        frames += 2 * x.result;
        count -= x.result;
    }
    return 0;
}

/* ---- the WAV file ---- */

static void put16(uint8_t *p, unsigned v)
{
    p[0] = v;
    p[1] = v >> 8;
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v & 0xffff);
    put16(p + 2, v >> 16);
}

static void wav_header(struct disc_audio *a)
{
    uint8_t h[44];
    uint32_t data = (uint32_t)(a->frames_written * 8);
    memcpy(h, "RIFF", 4);
    put32(h + 4, 36 + data);
    memcpy(h + 8, "WAVEfmt ", 8);
    put32(h + 16, 16);
    put16(h + 20, 1); /* PCM */
    put16(h + 22, 2);
    put32(h + 24, DISC_AUDIO_RATE);
    put32(h + 28, DISC_AUDIO_RATE * 8);
    put16(h + 32, 8);
    put16(h + 34, 32);
    memcpy(h + 36, "data", 4);
    put32(h + 40, data);
    fseek(a->wav, 0, SEEK_SET);
    fwrite(h, 1, sizeof h, a->wav);
    fseek(a->wav, 0, SEEK_END);
}

/* As fast as the device: wait until the frames written so far would have played. */
static int wav_write(struct disc_audio *a, const int32_t *frames, unsigned count)
{
    uint8_t bytes[8 * 256];
    for (unsigned done = 0; done < count;) {
        unsigned n = count - done < 256 ? count - done : 256;
        for (unsigned i = 0; i < 2 * n; i++)
            put32(bytes + 4 * i, (uint32_t)frames[2 * done + i]);
        if (fwrite(bytes, 8, n, a->wav) != n)
            return -1;
        done += n;
    }
    a->frames_written += count;
    uint64_t due_ns = a->frames_written * 1000000000ull / DISC_AUDIO_RATE;
    struct timespec t = a->started;
    t.tv_sec += due_ns / 1000000000ull;
    t.tv_nsec += due_ns % 1000000000ull;
    if (t.tv_nsec >= 1000000000) {
        t.tv_sec++;
        t.tv_nsec -= 1000000000;
    }
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL) == EINTR)
        ;
    return 0;
}

/* ---- the interface ---- */

struct disc_audio *disc_audio_open(const char *wav_path)
{
    struct disc_audio *a = calloc(1, sizeof *a);
    if (!a)
        return NULL;
    a->fd = -1;
    if (wav_path) {
        a->backend = WAV;
        a->wav = fopen(wav_path, "wb");
        if (!a->wav) {
            printf("audio: %s: %s\n", wav_path, strerror(errno));
            free(a);
            return NULL;
        }
        wav_header(a);
        clock_gettime(CLOCK_MONOTONIC, &a->started);
        printf("audio: WAV %s, %u Hz, 2 x S32_LE\n", wav_path, DISC_AUDIO_RATE);
        return a;
    }
    a->backend = PCM;
    const char *mode = getenv("FIIO_APP_AUDIO_MODE");
    printf("audio: FIIO_APP_AUDIO_MODE=%s\n", mode ? mode : "(unset)");
    if (!mode || strcmp(mode, "managed") != 0) { /* self: the app prepares the DAC */
        if (dac_prepare() < 0) {
            free(a);
            return NULL;
        }
        a->dac_prepared = 1;
    }
    if (pcm_open(a) < 0) {
        if (a->dac_prepared)
            dac_release();
        free(a);
        return NULL;
    }
    return a;
}

int disc_audio_write(struct disc_audio *a, const int32_t *frames, unsigned count)
{
    return a->backend == WAV ? wav_write(a, frames, count) : pcm_write(a, frames, count);
}

void disc_audio_close(struct disc_audio *a)
{
    if (!a)
        return;
    if (a->backend == WAV) {
        wav_header(a);
        fclose(a->wav);
    } else {
        pcm_close(a);
        if (a->dac_prepared)
            dac_release();
    }
    printf("audio: closed\n");
    free(a);
}

/* ---- the DAC, for `self` mode ----
 * Stock's preparation (mixer LO3_MUX = LI11, then CS43131 ioctls on /dev/cs43131 and
 * /dev/cs43131c) is being read from the firmware; until then `self` mode opens the PCM
 * with the DAC as it was. Use `managed` in app.json, where the supervisor prepares it. */

static int dac_prepare(void)
{
    printf("audio: self mode: DAC preparation not implemented yet; the PCM may stay silent\n");
    return 0;
}

static void dac_release(void)
{
}
