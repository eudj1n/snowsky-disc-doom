/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * See disc_audio.h. The PCM path is a minimal ALSA writer on raw ioctls, as a static musl
 * program cannot use the image's libraries: HW_PARAMS, SW_PARAMS, PREPARE, WRITEI_FRAMES, DROP.
 * None of these carries a time type, so musl's 64-bit time_t does not change their layout on
 * the player's 4.4 kernel; STATUS and SYNC_PTR do, and are not used.
 *
 * Stock's kernel has a stale-DMA-pointer bug: a stopped PCM must not be restarted on the same
 * handle. After an underrun the PCM is therefore closed and opened again (the DAC stays up).
 *
 * In `self` mode the app prepares the output as stock's supervisor does for `managed` apps
 * (snowsky-disc-qemu research/docs/reports/third-party-apps.md, "Audio preparation"): the mixer
 * routes DMA3 to I2S3 (LO3_MUX = LI11), then the CS43131 ioctls on the left DAC
 * (/dev/cs43131) and the right (/dev/cs43131c). The left descriptor powers the DACs: it stays
 * open until the PCM has closed.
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
#define CTL_DEVICE "/dev/snd/controlC0"
#define DAC_LEFT "/dev/cs43131"
#define DAC_RIGHT "/dev/cs43131c"

/* The layouts these numbers encode are the 4.4 kernel's for o32 (as stock's tinyalsa sends
   them): a header that disagrees fails here, not on the player. */
_Static_assert(SNDRV_PCM_IOCTL_HW_PARAMS == 0xc25c4111, "snd_pcm_hw_params");
_Static_assert(SNDRV_PCM_IOCTL_SW_PARAMS == 0xc0684113, "snd_pcm_sw_params");
_Static_assert(SNDRV_PCM_IOCTL_PREPARE == 0x20004140, "PREPARE");
_Static_assert(SNDRV_PCM_IOCTL_WRITEI_FRAMES == 0x800c4150, "snd_xferi");
_Static_assert(SNDRV_CTL_IOCTL_ELEM_LIST == 0xc0485510, "snd_ctl_elem_list");
_Static_assert(SNDRV_CTL_IOCTL_ELEM_INFO == 0xc1105511, "snd_ctl_elem_info");
_Static_assert(SNDRV_CTL_IOCTL_ELEM_WRITE == 0xc2c85513, "snd_ctl_elem_value");

/* The mixer: LO3_MUX is an enum of UNUSED, LI0 .. LI15; LI11 (DMA3 -> I2S3) is item 12. */
#define LO3_MUX "LO3_MUX"
#define LI11 12

/* CS43131 requests, stock's numbers. Power and mute go to the left DAC only and act on both. */
#define DAC_POWER_UP 0x20004d30
#define DAC_UNMUTE 0x20004d2e
#define DAC_L_MODE 0x80014d38
#define DAC_R_MODE 0x80014d3c
#define DAC_L_RATE 0x80014d34
#define DAC_R_RATE 0x80014d36
#define DAC_L_WIDTH 0x80014d29
#define DAC_R_WIDTH 0x80014d32
#define DAC_L_ATTENUATION_A 0x80014d2d
#define DAC_L_ATTENUATION_B 0x80014d42
#define DAC_R_ATTENUATION_A 0x80014d2f
#define DAC_R_ATTENUATION_B 0x80014d44
#define RATE_48000 2
#define WIDTH_32 0
#define ATTENUATION_STOCK 72 /* managed mode's: -36 dB at 0.5 dB a step (inferred) */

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

static int dac_prepare(int attenuation);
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

struct disc_audio *disc_audio_open(const char *wav_path, int attenuation)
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
        if (dac_prepare(attenuation < 0 || attenuation > 255 ? ATTENUATION_STOCK : attenuation) < 0) {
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

/* ---- the DAC, for `self` mode ---- */

static int dac_left = -1, dac_right = -1;

/* LO3_MUX = LI11, through raw control ioctls. The control is looked up by name; if this kernel
   does not resolve names, the list is searched as tinyalsa does. Item 12 must be named LI11. */
static int route_i2s3(void)
{
    struct snd_ctl_elem_info info;
    struct snd_ctl_elem_value value;
    int fd = open(CTL_DEVICE, O_RDWR | O_CLOEXEC), result = -1;
    if (fd < 0) {
        printf("audio: %s: %s\n", CTL_DEVICE, strerror(errno));
        return -1;
    }
    memset(&info, 0, sizeof info);
    info.id.iface = SNDRV_CTL_ELEM_IFACE_MIXER;
    strncpy((char *)info.id.name, LO3_MUX, sizeof info.id.name - 1);
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &info) < 0) {
        printf("audio: %s by name: %s; searching the list\n", LO3_MUX, strerror(errno));
        struct snd_ctl_elem_list list;
        memset(&list, 0, sizeof list);
        if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0 || list.count == 0)
            goto done;
        struct snd_ctl_elem_id *ids = calloc(list.count, sizeof *ids);
        list.space = list.count;
        list.pids = ids;
        unsigned numid = 0;
        if (ids && ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) == 0)
            for (unsigned i = 0; i < list.used && !numid; i++)
                if (strcmp((char *)ids[i].name, LO3_MUX) == 0)
                    numid = ids[i].numid;
        free(ids);
        memset(&info, 0, sizeof info);
        info.id.numid = numid;
        if (!numid || ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &info) < 0) {
            printf("audio: no %s control\n", LO3_MUX);
            goto done;
        }
    }
    if (info.type != SNDRV_CTL_ELEM_TYPE_ENUMERATED || info.value.enumerated.items <= LI11) {
        printf("audio: %s: type %d, %u items\n", LO3_MUX, info.type, info.value.enumerated.items);
        goto done;
    }
    info.value.enumerated.item = LI11;
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &info) < 0 || strcmp(info.value.enumerated.name, "LI11") != 0) {
        printf("audio: %s item %d is \"%s\", not LI11\n", LO3_MUX, LI11, info.value.enumerated.name);
        goto done;
    }
    memset(&value, 0, sizeof value);
    value.id.numid = info.id.numid;
    value.value.enumerated.item[0] = LI11;
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &value) < 0) {
        printf("audio: %s = LI11: %s\n", LO3_MUX, strerror(errno));
        goto done;
    }
    printf("audio: %s (numid %u) = LI11\n", LO3_MUX, info.id.numid);
    result = 0;
done:
    close(fd);
    return result;
}

/* Stock clears errno first and takes a negative result with errno still 0 as success. */
static int dac(int fd, const char *name, unsigned long request, int with_value, uint8_t value)
{
    errno = 0;
    int result = with_value ? ioctl(fd, request, &value) : ioctl(fd, request, 0);
    if (result < 0 && errno) {
        printf("audio: %s 0x%08lx (%u): %s\n", name, request, value, strerror(errno));
        return -1;
    }
    return 0;
}

static int dac_prepare(int attenuation)
{
    if (route_i2s3() < 0)
        return -1;
    dac_left = open(DAC_LEFT, O_RDWR | O_CLOEXEC); /* powers the DACs up and resets them */
    dac_right = open(DAC_RIGHT, O_RDWR | O_CLOEXEC);
    if (dac_left < 0 || dac_right < 0) {
        printf("audio: %s: %s\n", dac_left < 0 ? DAC_LEFT : DAC_RIGHT, strerror(errno));
        goto fail;
    }
    int L = dac_left, R = dac_right;
    if (dac(L, "power up", DAC_POWER_UP, 0, 0) < 0
        || dac(L, "left mode", DAC_L_MODE, 1, 3) < 0 || dac(R, "right mode", DAC_R_MODE, 1, 3) < 0
        || dac(L, "left mode", DAC_L_MODE, 1, 0) < 0 || dac(R, "right mode", DAC_R_MODE, 1, 0) < 0
        || dac(L, "left rate", DAC_L_RATE, 1, RATE_48000) < 0 || dac(R, "right rate", DAC_R_RATE, 1, RATE_48000) < 0
        || dac(L, "left width", DAC_L_WIDTH, 1, WIDTH_32) < 0 || dac(R, "right width", DAC_R_WIDTH, 1, WIDTH_32) < 0
        || dac(L, "left attenuation", DAC_L_ATTENUATION_A, 1, attenuation) < 0
        || dac(L, "left attenuation", DAC_L_ATTENUATION_B, 1, attenuation) < 0
        || dac(R, "right attenuation", DAC_R_ATTENUATION_A, 1, attenuation) < 0
        || dac(R, "right attenuation", DAC_R_ATTENUATION_B, 1, attenuation) < 0
        || dac(L, "unmute", DAC_UNMUTE, 0, 0) < 0)
        goto fail;
    printf("audio: DACs ready: 48 kHz, 32-bit, attenuation %d (-%d.%d dB)\n", attenuation, attenuation / 2,
           attenuation % 2 * 5);
    return 0;
fail:
    dac_release();
    return -1;
}

/* As stock's supervisor: the left DAC first (its close mutes and powers both down). */
static void dac_release(void)
{
    if (dac_left >= 0)
        close(dac_left);
    if (dac_right >= 0)
        close(dac_right);
    dac_left = dac_right = -1;
}
