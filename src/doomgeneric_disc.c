/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * doomgeneric's platform layer for the FiiO SNOWSKY DISC, as a stock V2.73 third-party app.
 *
 * The supervisor (stock mq_player --app) starts us with no arguments, in our own folder, so
 * main() reads doom.args there. The picture is doomgeneric's 320x200 drawn 1:1 in the middle
 * of the round 360x360 panel, which is mounted upside down. Keys come from event0 as the
 * kernel's gesture codes, touch from event1 (tools/fbtest/fbtest.c is the tested reference for
 * the framebuffer and both devices). The controls are docs/controls.md.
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

#include "d_event.h"
#include "d_loop.h"
#include "i_timer.h"
#include "doomgeneric.h"
#include "doomkeys.h"
#include "doomstat.h"
#include "i_system.h"
#include "m_controls.h"

/* <linux/input.h> is left out: its KEY_* names collide with doomkeys.h. */
#define EV_SYN 0
#define EV_KEY 1
#define EV_ABS 3
#define ABS_X 0x00
#define ABS_Y 0x01
#define ABS_MT_POSITION_X 0x35
#define ABS_MT_POSITION_Y 0x36
#define ABS_MT_TRACKING_ID 0x39
#define BTN_TOUCH 0x14a

#define PANEL 360
#define VIEW_X ((PANEL - DOOMGENERIC_RESX) / 2) /* logical left edge of the picture */
#define VIEW_Y ((PANEL - DOOMGENERIC_RESY) / 2) /* logical top edge */
#define TAP_HOLD_MS 80 /* a single/double press reaches us as press+release at once */
#define KEY_NEXT_WEAPON ']' /* unbound in Doom; ours for key_nextweapon */
/* Touch, in logical pixels (what the user sees, 0..359) and milliseconds. */
#define TOUCH_TAP_MS 400 /* a touch shorter than this that stays within TOUCH_SLOP is a tap */
#define TOUCH_SLOP 10
#define STICK_DEAD 12 /* vertical offset from touch-down before walking */
#define TURN_DEAD 6 /* horizontal offset before turning */
#define MENU_UP_BELOW 140 /* menu taps: above this line up, below MENU_DOWN_FROM down, else select */
#define MENU_DOWN_FROM 220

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

static uint64_t clock_ms(clockid_t clock)
{
    struct timespec t;
    clock_gettime(clock, &t);
    return (uint64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static uint64_t now_ms(void)
{
    return clock_ms(CLOCK_MONOTONIC);
}

static void push(int pressed, unsigned char key)
{
    if (head - tail < QUEUE)
        queue[head++ % QUEUE] = (uint16_t)((pressed ? 0x100 : 0) | key);
}

static void release_at(unsigned char key, uint64_t due)
{
    if (later_count < QUEUE) {
        later[later_count].due = due;
        later[later_count++].key = key;
    }
}

/* Drop the releases still waiting for `key`: it is pressed again. */
static void cancel_release(unsigned char key)
{
    for (unsigned i = 0; i < later_count;)
        if (later[i].key == key)
            later[i] = later[--later_count];
        else
            i++;
}

/* A whole tap: pressed now, released after Doom has seen it for a few tics. */
static void tap(unsigned char key)
{
    push(1, key);
    release_at(key, now_ms() + TAP_HOLD_MS);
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

    /* The configuration is never loaded (doomgeneric compiles that out), so these stay. */
    joybspeed = 29; /* always run: the vanilla setting, any value past the joystick's buttons */
    key_nextweapon = KEY_NEXT_WEAPON;

    keys_fd = open_input("/dev/input/event0");
    touch_fd = open_input("/dev/input/event1");
}

/* Every STATS_MS: frames shown, game tics run and the process's CPU time, all threads
   (100% = one core). */
#define STATS_MS 10000
static void frame_stats(void)
{
    static unsigned frames;
    static int tics_since;
    static uint64_t since, cpu_since;
    uint64_t now = now_ms(), cpu = clock_ms(CLOCK_PROCESS_CPUTIME_ID);
    if (!since) {
        since = now;
        cpu_since = cpu;
        tics_since = gametic;
        return;
    }
    frames++;
    if (now - since < STATS_MS)
        return;
    unsigned wall = now - since, fps10 = frames * 10000u / wall, cpu100 = (cpu - cpu_since) * 100 / wall;
    printf("disc: %u frames, %d tics in %u ms: %u.%u fps, cpu %u%%\n", frames, gametic - tics_since, wall,
           fps10 / 10, fps10 % 10, cpu100);
    frames = 0;
    since = now;
    cpu_since = cpu;
    tics_since = gametic;
}

/* The picture's rows into the page not shown, rotated 180 degrees, then pan to it. */
void DG_DrawFrame(void)
{
    frame_stats();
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

static int in_game(void)
{
    return gamestate == GS_LEVEL && !menuactive && !demoplayback; /* the title runs demos */
}

/* A hold arrives as value 1, repeats as 2, and 0 at the release. */
static void hold(int value, unsigned char key)
{
    if (value == 1)
        push(1, key);
    else if (value == 0)
        push(0, key);
}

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
    case DISC_PLAY_DOUBLE:
        if (value == 1)
            tap(KEY_NEXT_WEAPON);
        break;
    case DISC_PLAY_HOLD: /* fire for as long as it is held */
        hold(value, KEY_FIRE);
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
        hold(value, KEY_STRAFE_R);
        break;
    case DISC_VOL_DOWN_HOLD:
        hold(value, KEY_STRAFE_L);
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

/* One finger. In the game, a touch below the picture fires from touch-down until it lifts. On
   the picture and above it, a drag is a stick anchored where it began: up and down walk, left
   and right turn in proportion; a tap uses on the picture and opens the automap above it.
   Elsewhere (menus, title, intermission) a tap moves up or down or selects. */
static struct {
    int raw_x, raw_y, contact; /* as reported since the last SYN_REPORT */
    int down, x0, y0, x, y, moved, game, firing;
    uint64_t t0;
    unsigned char walking; /* KEY_UPARROW or KEY_DOWNARROW while held, else 0 */
} touch;

static void walk(unsigned char key)
{
    if (touch.walking == key)
        return;
    if (touch.walking)
        push(0, touch.walking);
    if (key)
        push(1, key);
    touch.walking = key;
}

static void touch_tap(void)
{
    printf("disc: tap %d,%d %s\n", touch.x0, touch.y0, touch.game ? "game" : menuactive ? "menu" : "screen");
    if (touch.game) {
        if (touch.y0 < VIEW_Y)
            tap(KEY_TAB);
        else /* the picture: doors, switches, and a respawn after death */
            tap(KEY_USE);
    } else if (menuactive && touch.y0 < MENU_UP_BELOW) {
        tap(KEY_UPARROW);
    } else if (menuactive && touch.y0 >= MENU_DOWN_FROM) {
        tap(KEY_DOWNARROW);
    } else { /* select; yes; and past the title or an intermission */
        tap(KEY_USE);
        tap(KEY_ENTER);
        tap('y');
    }
}

static void touch_frame(void)
{
    int x = PANEL - 1 - touch.raw_x, y = PANEL - 1 - touch.raw_y;
    if (touch.contact && !touch.down) {
        touch.down = 1;
        touch.x0 = touch.x = x;
        touch.y0 = touch.y = y;
        touch.t0 = now_ms();
        touch.moved = 0;
        touch.game = in_game();
        touch.firing = touch.game && y >= VIEW_Y + DOOMGENERIC_RESY;
        if (touch.firing) {
            printf("disc: fire %d,%d\n", x, y);
            cancel_release(KEY_FIRE);
            push(1, KEY_FIRE);
        }
    } else if (touch.contact) {
        touch.x = x;
        touch.y = y;
        if (touch.firing)
            return;
        if (abs(x - touch.x0) > TOUCH_SLOP || abs(y - touch.y0) > TOUCH_SLOP)
            touch.moved = 1;
        if (touch.game && in_game()) {
            int dy = y - touch.y0;
            walk(dy < -STICK_DEAD ? KEY_UPARROW : dy > STICK_DEAD ? KEY_DOWNARROW : 0);
        }
    } else if (touch.down) {
        touch.down = 0;
        if (touch.firing) { /* a short touch still fires once: Doom must see it for a tic */
            touch.firing = 0;
            release_at(KEY_FIRE, touch.t0 + TAP_HOLD_MS);
            return;
        }
        walk(0);
        if (!touch.moved && now_ms() - touch.t0 < TOUCH_TAP_MS)
            touch_tap();
    }
}

static void touch_event(const struct event32 *e)
{
    if (e->type == EV_ABS && (e->code == ABS_MT_POSITION_X || e->code == ABS_X))
        touch.raw_x = e->value;
    else if (e->type == EV_ABS && (e->code == ABS_MT_POSITION_Y || e->code == ABS_Y))
        touch.raw_y = e->value;
    else if (e->type == EV_ABS && e->code == ABS_MT_TRACKING_ID)
        touch.contact = e->value >= 0;
    else if (e->type == EV_KEY && e->code == BTN_TOUCH)
        touch.contact = e->value != 0;
    else if (e->type == EV_SYN && e->code == 0)
        touch_frame();
}

/* Turning, posted once for every I_GetEvent, which G_BuildTiccmd follows: Doom assigns, not
   adds, a mouse event's data2, and turns right by 8 * data2 angle units in that tic (a key
   turn is 640). Gentle near the anchor, quick at the edge: 30 px is 16, 100 px 116. */
static void post_turn(void)
{
    if (!touch.down || !touch.game || touch.firing || !in_game())
        return;
    int dx = touch.x - touch.x0;
    int d = abs(dx) - TURN_DEAD;
    if (d <= 0)
        return;
    int amount = (d + d * d / 64) / 2;
    event_t e = {ev_mouse, 0, dx > 0 ? amount : -amount, 0, 0};
    D_PostEvent(&e);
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
        touch_event(&e);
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
    if (head == tail) {
        post_turn(); /* I_GetEvent's loop ends here */
        return 0;
    }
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

/* doomgeneric's TryRunTics (an older Chocolate Doom) checks the clock right after its wait
   loop has built the next tic, and returns without running it: each tic took two frames, the
   first drawing the old picture again. A frame that starts in a new tic period finds the tic
   ready and skips that loop, so each tic is drawn once, as in vanilla Doom. -timedemo
   (singletics) still runs as fast as it can. */
static void wait_for_tic(void)
{
    static int last = -1;
    int now;
    if (singletics)
        return;
    while ((now = I_GetTime()) == last && !terminate)
        DG_SleepMs(1);
    last = now;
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
    for (;;) {
        wait_for_tic();
        doomgeneric_Tick();
    }
}
