/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * doomgeneric's platform layer for the FiiO SNOWSKY DISC, as a stock V2.73 third-party app.
 *
 * The supervisor (stock mq_player --app) starts us with no arguments, in our own folder, so
 * main() reads doom.args there. The picture is doomgeneric's 320x200 drawn 1:1 in the middle
 * of the round 360x360 panel, which is mounted upside down. Keys come from event0 as the
 * kernel's gesture codes, touch from event1 (tools/fbtest/fbtest.c is the tested reference for
 * the framebuffer and both devices); src/input.c turns them into Doom's input (docs/controls.md).
 * Output goes to doom.log here, or nowhere: the supervisor would append stderr to internal
 * flash. Each key and tap is logged, up to EVENT_LINES of them.
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <signal.h>
#include <stdarg.h>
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
#include "doomstat.h"
#include "i_system.h"
#include "m_controls.h"
#include "p_saveg.h"

#include "input.h"
#include "screen.h"

static volatile sig_atomic_t terminate;
static uint8_t *fbmem;
static struct fb_var_screeninfo var;
static struct fb_fix_screeninfo fix;
static int fbfd = -1, page, first_yoffset, keys_fd = -1, touch_fd = -1;
static uint64_t start_ms;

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
    if (var.xres != PANEL || var.yres != PANEL || var.bits_per_pixel != 32 || var.yres_virtual < 2 * PANEL ||
        fix.line_length < PANEL * 4 || fix.smem_len < (size_t)2 * PANEL * fix.line_length)
        I_Error("disc: unexpected framebuffer geometry");
    fbmem = mmap(NULL, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (fbmem == MAP_FAILED) {
        fbmem = NULL;
        I_Error("disc: mmap: %s", strerror(errno));
    }
    first_yoffset = var.yoffset; /* only to give it back at exit */
    page = screen_start_page(var.yoffset, var.yres);
    /* Pages 0 and 1 black once, the one on display too: DG_DrawFrame then writes only the
       picture, so whatever else either page held would stay around it. */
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

/* The picture into the page not shown, then pan to it. */
void DG_DrawFrame(void)
{
    frame_stats();
    page ^= 1;
    screen_draw(fbmem + (size_t)page * var.yres * fix.line_length, fix.line_length, DG_ScreenBuffer);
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

/* m_menu.c's state, which no header declares. */
extern int messageToPrint, saveStringEnter, saveSlot;
extern boolean messageNeedsInput;
extern char savegamestrings[10][SAVESTRINGSIZE];

/* Where the game is, for src/input.c. */
static struct input_context context(void)
{
    static char level[8];
    int game = gamestate == GS_LEVEL && !menuactive && !demoplayback; /* the title runs demos */
    if (gamemode == commercial)
        snprintf(level, sizeof level, "MAP%02d", gamemap);
    else
        snprintf(level, sizeof level, "E%dM%d", gameepisode, gamemap);
    struct input_context ctx = {
        .game = game,
        .menu = menuactive,
        .dead = game && players[consoleplayer].playerstate == PST_DEAD,
        .prompt = menuactive && messageToPrint && messageNeedsInput,
        .typing = menuactive && saveStringEnter,
        .typed = saveStringEnter ? (int)strlen(savegamestrings[saveSlot]) : 0,
        .level = level,
    };
    return ctx;
}

/* A key's or a tap's line: the first EVENT_LINES of them, about 50 KB, then a note. A long
   session's log grows only by the stats lines, one of each per 10 s. */
#define EVENT_LINES 2000
void input_log(const char *format, ...)
{
    static unsigned lines;
    if (lines > EVENT_LINES)
        return;
    if (lines++ == EVENT_LINES) {
        printf("disc: %d key and tap lines; no more of them in this log\n", EVENT_LINES);
        return;
    }
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
}

static void poll_input(void)
{
    struct event32 e;
    struct input_context ctx = context();
    /* read() == 0 is the emulator's quiet file; EAGAIN the player's quiet device. */
    while (keys_fd >= 0 && read(keys_fd, &e, sizeof e) == (ssize_t)sizeof e)
        if (e.type == EV_KEY) {
            input_log("disc: key 0x%x %d\n", e.code, e.value);
            input_key(e.code, e.value, &ctx, now_ms());
        }
    while (touch_fd >= 0 && read(touch_fd, &e, sizeof e) == (ssize_t)sizeof e)
        input_touch(&e, &ctx, now_ms());
    input_release_due(now_ms());
}

/* Turning, posted once for every I_GetEvent, which G_BuildTiccmd follows. */
static void post_turn(void)
{
    struct input_context ctx = context();
    int amount = input_turn(&ctx);
    if (amount) {
        event_t e = {ev_mouse, 0, amount, 0, 0};
        D_PostEvent(&e);
    }
}

int DG_GetKey(int *pressed, unsigned char *key)
{
    if (terminate) {
        terminate = 0;
        printf("disc: SIGTERM\n");
        I_Quit(); /* the exit functions; one of them exits */
    }
    if (!input_pending())
        poll_input();
    if (!input_pop(pressed, key)) {
        post_turn(); /* I_GetEvent's loop ends here, unless a changed context released keys */
        return input_pop(pressed, key);
    }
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

/* stdout and stderr to doom.log in our folder, or to /dev/null if that fails (a full or
   read-only card): never left to the supervisor, which appends them to internal flash. */
static void redirect_output(void)
{
    int fd = open("doom.log", O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0 || dup2(fd, 1) < 0 || dup2(fd, 2) < 0) {
        if (fd > 2)
            close(fd);
        fd = open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (fd >= 0) {
            dup2(fd, 1);
            dup2(fd, 2);
        }
    }
    if (fd > 2)
        close(fd);
}

int main(int argc, char **argv)
{
    redirect_output();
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
