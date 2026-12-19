/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * doomgeneric's platform layer for the FiiO SNOWSKY DISC, as a stock V2.73 third-party app.
 *
 * The supervisor (stock mq_player --app) starts us with no arguments, in our own folder, so
 * main() reads doom.args there. The picture is doomgeneric's 320x200 drawn 1:1 in the middle
 * of the round 360x360 panel, which is mounted upside down. Keys come from event0 as the
 * kernel's gesture codes (tools/fbtest/fbtest.c is the tested reference for all of this).
 * Output goes to doom.log here: the supervisor would append stderr to internal flash.
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "doomgeneric.h"
#include "doomkeys.h"
#include "i_system.h"

/* <linux/input.h> is left out: its KEY_* names collide with doomkeys.h. */
#define EV_SYN 0
#define EV_KEY 1
#define EV_ABS 3

#define PANEL 360
#define VIEW_X ((PANEL - DOOMGENERIC_RESX) / 2) /* logical left edge of the picture */
#define VIEW_Y ((PANEL - DOOMGENERIC_RESY) / 2) /* logical top edge */
#define TAP_HOLD_MS 80 /* a single/double press reaches us as press+release at once */

/* The 4.4 kernel's input_event: musl's time_t is 64-bit, so read 16-byte records. */
struct event32 {
    int32_t sec, usec;
    uint16_t type, code;
    int32_t value;
};

/* The player's key gestures on event0 (snowsky-disc-qemu emulator/docs/keys.md). */
enum {
    DISC_PLAY = 0xfa, DISC_PLAY_DOUBLE = 0x10d, DISC_PLAY_HOLD = 0x10c,
    DISC_VOL_UP = 0xfb, DISC_VOL_UP_DOUBLE = 0x10a, DISC_VOL_UP_HOLD = 0x107,
    DISC_VOL_DOWN = 0xfc, DISC_VOL_DOWN_DOUBLE = 0x10b, DISC_VOL_DOWN_HOLD = 0x106,
    DISC_POWER = 0x103, DISC_POWER_ON = 0x109, DISC_POWER_HOLD = 0x108,
};

static volatile sig_atomic_t terminate;
static uint8_t *fbmem;
static struct fb_var_screeninfo var;
static struct fb_fix_screeninfo fix;
static int fbfd = -1, page, first_yoffset, keys_fd = -1, touch_fd = -1;
static uint64_t start_ms;

/* Doom key events, pressed in bit 8. Releases of a tap wait in `later` until due. */
#define QUEUE 64
static uint16_t queue[QUEUE];
static unsigned head, tail;
static struct { uint64_t due; unsigned char key; } later[QUEUE];
static unsigned later_count;

static uint64_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void push(int pressed, unsigned char key)
{
    if (head - tail < QUEUE)
        queue[head++ % QUEUE] = (uint16_t)((pressed ? 0x100 : 0) | key);
}

/* A whole tap: pressed now, released after Doom has seen it for a few tics. */
static void tap(unsigned char key)
{
    push(1, key);
    if (later_count < QUEUE) {
        later[later_count].due = now_ms() + TAP_HOLD_MS;
        later[later_count++].key = key;
    }
}

static void on_term(int signal_number)
{
    (void)signal_number;
    terminate = 1;
}

/* Every exit but a signal's: doomgeneric leaves through exit() in several places. */
static void restore_screen(void)
{
    printf("disc: exit\n");
    if (fbfd >= 0 && fbmem) {
        var.yoffset = first_yoffset; /* give stock its page back */
        ioctl(fbfd, FBIOPAN_DISPLAY, &var);
    }
}

/* I_Quit() runs doomgeneric's exit functions and returns (its exit(0) is upstream's ORIGCODE).
   Usually D_Endoom, one of them, exits first; this one, registered first, runs last. */
static void quit(void)
{
    exit(0);
}

static int open_input(const char *path)
{
    struct event32 e;
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        printf("disc: %s: %s\n", path, strerror(errno));
        return -1;
    }
    while (read(fd, &e, sizeof e) == (ssize_t)sizeof e) /* drop the launching tap's tail */
        ;
    return fd;
}

void DG_Init(void)
{
    start_ms = now_ms();
    fbfd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (fbfd < 0 || ioctl(fbfd, FBIOGET_VSCREENINFO, &var) < 0 || ioctl(fbfd, FBIOGET_FSCREENINFO, &fix) < 0)
        I_Error("disc: /dev/fb0: %s", strerror(errno));
    printf("disc: fb0 %ux%u virtual %ux%u bpp %u line %u red@%u\n", var.xres, var.yres, var.xres_virtual,
           var.yres_virtual, var.bits_per_pixel, fix.line_length, var.red.offset);
    if (var.xres != PANEL || var.yres != PANEL || var.bits_per_pixel != 32 || var.yres_virtual < 2 * PANEL)
        I_Error("disc: unexpected framebuffer geometry");
    fbmem = mmap(NULL, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (fbmem == MAP_FAILED) {
        fbmem = NULL;
        I_Error("disc: mmap: %s", strerror(errno));
    }
    first_yoffset = var.yoffset;
    page = var.yoffset / var.yres;
    /* Both pages black once: DG_DrawFrame then writes only the picture's rows. */
    memset(fbmem, 0, (size_t)2 * var.yres * fix.line_length);
    atexit(restore_screen);
    I_AtExit(quit, false);

    keys_fd = open_input("/dev/input/event0");
    touch_fd = open_input("/dev/input/event1");
}

/* The picture's rows into the page not shown, rotated 180 degrees, then pan to it. */
void DG_DrawFrame(void)
{
    page ^= 1;
    uint8_t *base = fbmem + (size_t)page * var.yres * fix.line_length;
    for (int y = 0; y < DOOMGENERIC_RESY; y++) {
        const uint32_t *src = DG_ScreenBuffer + y * DOOMGENERIC_RESX;
        uint32_t *dst = (uint32_t *)(base + (size_t)(PANEL - 1 - (VIEW_Y + y)) * fix.line_length)
                        + (PANEL - 1 - VIEW_X);
        for (int x = 0; x < DOOMGENERIC_RESX; x++)
            *dst-- = src[x];
    }
    var.yoffset = page * var.yres;
    ioctl(fbfd, FBIOPAN_DISPLAY, &var);
}

void DG_SleepMs(uint32_t ms)
{
    usleep(ms * 1000);
}

uint32_t DG_GetTicksMs(void)
{
    return (uint32_t)(now_ms() - start_ms);
}

/* Keys only for now (docs/plan.md step 1); touch comes with step 4. */
static void key_event(unsigned code, int value)
{
    switch (code) {
    case DISC_PLAY: /* use in the game; select in menus; yes in a prompt */
        if (value == 1) {
            tap(KEY_USE);
            tap(KEY_ENTER);
            tap('y');
        }
        break;
    case DISC_PLAY_DOUBLE: /* one shot */
        if (value == 1)
            tap(KEY_FIRE);
        break;
    case DISC_PLAY_HOLD: /* fire for as long as it is held */
        if (value == 1)
            push(1, KEY_FIRE);
        else if (value == 0)
            push(0, KEY_FIRE);
        break;
    case DISC_VOL_UP:
        if (value == 1)
            tap(KEY_UPARROW);
        break;
    case DISC_VOL_DOWN:
        if (value == 1)
            tap(KEY_DOWNARROW);
        break;
    case DISC_VOL_UP_HOLD:
        if (value == 1)
            push(1, KEY_STRAFE_R);
        else if (value == 0)
            push(0, KEY_STRAFE_R);
        break;
    case DISC_VOL_DOWN_HOLD:
        if (value == 1)
            push(1, KEY_STRAFE_L);
        else if (value == 0)
            push(0, KEY_STRAFE_L);
        break;
    case DISC_POWER:
    case DISC_POWER_ON: /* the menu; back */
        if (value == 1)
            tap(KEY_ESCAPE);
        break;
    default: /* Power hold (0x108) is the supervisor's: it ends the app */
        break;
    }
}

static void poll_input(void)
{
    struct event32 e;
    /* read() == 0 is the emulator's quiet file; EAGAIN the player's quiet device. */
    while (keys_fd >= 0 && read(keys_fd, &e, sizeof e) == (ssize_t)sizeof e)
        if (e.type == EV_KEY) {
            printf("disc: key 0x%x %d\n", e.code, e.value);
            key_event(e.code, e.value);
        }
    while (touch_fd >= 0 && read(touch_fd, &e, sizeof e) == (ssize_t)sizeof e)
        ; /* drained until touch is mapped */
    uint64_t now = now_ms();
    for (unsigned i = 0; i < later_count;) {
        if (later[i].due <= now) {
            push(0, later[i].key);
            later[i] = later[--later_count];
        } else {
            i++;
        }
    }
}

int DG_GetKey(int *pressed, unsigned char *key)
{
    if (terminate) {
        terminate = 0;
        printf("disc: SIGTERM\n");
        I_Quit(); /* the exit functions; one of them exits */
    }
    if (head == tail)
        poll_input();
    if (head == tail)
        return 0;
    uint16_t item = queue[tail++ % QUEUE];
    *pressed = item >> 8;
    *key = item & 0xff;
    return 1;
}

void DG_SetWindowTitle(const char *title)
{
    printf("disc: title %s\n", title);
}

/* doom.args, split at whitespace (no quoting), goes before the arguments we were given.
   doomgeneric's own @responsefile loader is compiled out (ORIGCODE in m_argv.c). */
static char **with_args_file(int *argc, char **argv)
{
    static char text[1024];
    FILE *file = fopen("doom.args", "r");
    if (!file)
        return argv;
    size_t length = fread(text, 1, sizeof text - 1, file);
    fclose(file);
    text[length] = 0;
    char **args = calloc(*argc + length / 2 + 2, sizeof *args);
    int count = 0;
    args[count++] = argv[0];
    for (char *word = strtok(text, " \t\r\n"); word; word = strtok(NULL, " \t\r\n"))
        args[count++] = word;
    for (int i = 1; i < *argc; i++)
        args[count++] = argv[i];
    printf("disc: %d arguments from doom.args\n", count - *argc);
    *argc = count;
    return args;
}

int main(int argc, char **argv)
{
    int log = open("doom.log", O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (log >= 0) {
        dup2(log, 1);
        dup2(log, 2);
        close(log);
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    printf("disc: start, pid %d, argc %d:", (int)getpid(), argc);
    for (int i = 0; i < argc; i++)
        printf(" [%s]", argv[i]);
    printf("\n");
    argv = with_args_file(&argc, argv);
    signal(SIGTERM, on_term);
    signal(SIGINT, on_term);

    doomgeneric_Create(argc, argv);
    for (;;)
        doomgeneric_Tick();
}
