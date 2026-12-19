/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * fbtest: a check of the app pipeline on the SNOWSKY DISC (V2.73 third-party apps).
 *
 * Not part of Doom. It exercises what Doom's platform code will need, the same way:
 * the framebuffer (two pages, pan flips, the panel mounted upside down), the touch panel
 * and the keys as raw evdev, SIGTERM from the supervisor, and a log in its own folder.
 *
 * On screen, as the user should see it: red top-left, green top-right, blue bottom-left,
 * yellow bottom-right, a white arrow pointing up. A touch leaves a white dot where the
 * finger was. Play toggles the colours; Play's double press, SIGTERM or 120 s end it.
 * Its log, fbtest.log, is in its folder (the supervisor starts it there, with no arguments).
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define W 360
#define H 360
#define RUN_SECONDS 120

/* The 4.4 kernel's input_event. musl's time_t is 64-bit, so <linux/input.h>'s struct
   input_event does not match what the kernel writes: read 16-byte records instead. */
struct event32 {
    int32_t sec, usec;
    uint16_t type, code;
    int32_t value;
};

enum { DISC_PLAY = 0xfa, DISC_PLAY_DOUBLE = 0x10d, DISC_VOL_UP = 0xfb, DISC_VOL_DOWN = 0xfc };

static volatile sig_atomic_t stopping;
static FILE *logfile;
static uint32_t frame[W * H];
static uint8_t *fbmem;
static struct fb_var_screeninfo var;
static struct fb_fix_screeninfo fix;
static int fbfd = -1, page, first_yoffset, inverted;

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static void say(const char *format, ...)
{
    va_list args;
    if (!logfile)
        return;
    fprintf(logfile, "%.3f ", now());
    va_start(args, format);
    vfprintf(logfile, format, args);
    va_end(args);
    fputc('\n', logfile);
    fflush(logfile);
}

static void on_term(int signal_number)
{
    (void)signal_number;
    stopping = 1;
}

/* (x, y) as the user sees the screen. The panel is mounted upside down. */
static void put(int x, int y, uint32_t colour)
{
    if (x >= 0 && y >= 0 && x < W && y < H)
        frame[(H - 1 - y) * W + (W - 1 - x)] = colour;
}

static void fill(int x0, int y0, int w, int h, uint32_t colour)
{
    for (int y = y0; y < y0 + h; y++)
        for (int x = x0; x < x0 + w; x++)
            put(x, y, colour);
}

static void draw_card(void)
{
    /* 0x00RRGGBB: the framebuffer is BGRX in memory, red at bit 16. */
    uint32_t tl = 0xff0000, tr = 0x00ff00, bl = 0x0000ff, br = 0xffff00;
    if (inverted) {
        tl = ~tl & 0xffffff; tr = ~tr & 0xffffff; bl = ~bl & 0xffffff; br = ~br & 0xffffff;
    }
    fill(0, 0, W / 2, H / 2, tl);
    fill(W / 2, 0, W / 2, H / 2, tr);
    fill(0, H / 2, W / 2, H / 2, bl);
    fill(W / 2, H / 2, W / 2, H / 2, br);
    for (int row = 0; row < 60; row++) /* the arrow's head, pointing up */
        fill(W / 2 - row, 70 + row, 2 * row + 1, 1, 0xffffff);
    fill(W / 2 - 15, 130, 30, 90, 0xffffff); /* its shaft */
}

/* Draw into the page not shown, then pan to it: never write the displayed page. */
static void flip(void)
{
    page ^= 1;
    uint8_t *base = fbmem + (size_t)page * var.yres * fix.line_length;
    for (int y = 0; y < H; y++)
        memcpy(base + (size_t)y * fix.line_length, frame + y * W, W * 4);
    var.yoffset = page * var.yres;
    if (ioctl(fbfd, FBIOPAN_DISPLAY, &var) < 0)
        say("pan: %s", strerror(errno));
}

static int open_input(const char *path, const char *want)
{
    char name[64] = "";
    int fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        say("%s: %s", path, strerror(errno));
        return -1;
    }
    ioctl(fd, EVIOCGNAME(sizeof name), name);
    say("%s: %s (want %s)", path, name, want);
    /* Drop what is already queued, such as the release of the tap that launched us. */
    struct event32 e;
    while (read(fd, &e, sizeof e) == (ssize_t)sizeof e)
        ;
    return fd;
}

int main(void)
{
    logfile = fopen("fbtest.log", "w");
    say("start, pid %d", (int)getpid());
    signal(SIGTERM, on_term);
    signal(SIGINT, on_term);

    fbfd = open("/dev/fb0", O_RDWR);
    if (fbfd < 0 || ioctl(fbfd, FBIOGET_VSCREENINFO, &var) < 0 || ioctl(fbfd, FBIOGET_FSCREENINFO, &fix) < 0) {
        say("fb0: %s", strerror(errno));
        return 1;
    }
    say("fb0: %ux%u virtual %ux%u bpp %u line %u smem %u red@%u", var.xres, var.yres, var.xres_virtual,
        var.yres_virtual, var.bits_per_pixel, fix.line_length, fix.smem_len, var.red.offset);
    if (var.xres != W || var.yres != H || var.bits_per_pixel != 32 || var.yres_virtual < 2 * H) {
        say("unexpected geometry");
        return 1;
    }
    fbmem = mmap(NULL, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (fbmem == MAP_FAILED) {
        say("mmap: %s", strerror(errno));
        return 1;
    }
    first_yoffset = var.yoffset;
    page = var.yoffset / var.yres; /* flip() draws into the other one first */

    int keys = open_input("/dev/input/event0", "x2000_key");
    int touch = open_input("/dev/input/event1", "cst816t");
    int x = -1, y = -1, down = 0, dirty = 1;
    double end = now() + RUN_SECONDS;

    draw_card();
    while (!stopping && now() < end) {
        struct event32 e;
        while (keys >= 0 && read(keys, &e, sizeof e) == (ssize_t)sizeof e) {
            if (e.type != EV_KEY)
                continue;
            say("key 0x%x %d", e.code, e.value);
            if (e.code == DISC_PLAY && e.value == 1) {
                inverted = !inverted;
                draw_card();
                dirty = 1;
            } else if (e.code == DISC_PLAY_DOUBLE && e.value == 1) {
                stopping = 1;
            }
        }
        /* read() == 0 is the emulator's quiet file; EAGAIN the player's quiet device. */
        while (touch >= 0 && read(touch, &e, sizeof e) == (ssize_t)sizeof e) {
            if (e.type == EV_ABS && (e.code == ABS_MT_POSITION_X || e.code == ABS_X))
                x = e.value;
            else if (e.type == EV_ABS && (e.code == ABS_MT_POSITION_Y || e.code == ABS_Y))
                y = e.value;
            else if (e.type == EV_KEY && e.code == BTN_TOUCH)
                down = e.value;
            else if (e.type == EV_SYN && x >= 0 && y >= 0) {
                /* Raw coordinates are the framebuffer's; the user saw (359 - x, 359 - y). */
                int ux = W - 1 - x, uy = H - 1 - y;
                say("touch %s at %d,%d (raw %d,%d)", down ? "down" : "up", ux, uy, x, y);
                fill(ux - 4, uy - 4, 9, 9, 0xffffff);
                dirty = 1;
            }
        }
        if (dirty) {
            flip();
            dirty = 0;
        }
        usleep(20000);
    }

    say("exit: %s", stopping ? "asked" : "timeout");
    var.yoffset = first_yoffset; /* give stock its page back */
    ioctl(fbfd, FBIOPAN_DISPLAY, &var);
    if (logfile)
        fclose(logfile);
    return 0;
}
