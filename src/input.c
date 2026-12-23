/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The player's keys and touch as Doom's input (docs/controls.md): key events through a queue,
 * and the touch stick's turn as a mouse movement. See input.h.
 */
#include <stdlib.h>
#include <string.h>

#include "doomkeys.h"
#include "input.h"
#include "screen.h"

#define TAP_HOLD_MS 80 /* a single/double press reaches us as press+release at once */
/* Touch, in logical pixels and milliseconds. */
#define TOUCH_TAP_MS 400 /* a touch shorter than this that stays within TOUCH_SLOP is a tap */
#define TOUCH_SLOP 10
#define STICK_DEAD 12 /* vertical offset from touch-down before walking */
#define TURN_DEAD 6 /* horizontal offset before turning */
#define MENU_UP_BELOW 140 /* menu taps: above this line up, below MENU_DOWN_FROM down, else select */
#define MENU_DOWN_FROM 220

/* The player's key gestures on event0 (snowsky-disc-qemu emulator/docs/keys.md). */
enum {
    DISC_PLAY = 0xfa, DISC_PLAY_DOUBLE = 0x10d, DISC_PLAY_HOLD = 0x10c,
    DISC_VOL_UP = 0xfb, DISC_VOL_UP_DOUBLE = 0x10a, DISC_VOL_UP_HOLD = 0x107,
    DISC_VOL_DOWN = 0xfc, DISC_VOL_DOWN_DOUBLE = 0x10b, DISC_VOL_DOWN_HOLD = 0x106,
    DISC_POWER = 0x103, DISC_POWER_ON = 0x109, DISC_POWER_HOLD = 0x108,
};

/* Doom key events, pressed in bit 8. Releases of a tap wait in `later` until due. */
#define QUEUE 64
static uint16_t queue[QUEUE];
static unsigned head, tail;
static struct { uint64_t due; unsigned char key; } later[QUEUE];
static unsigned later_count;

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

void input_reset(void)
{
    head = tail = later_count = 0;
    memset(&touch, 0, sizeof touch);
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
static void tap(unsigned char key, uint64_t now)
{
    push(1, key);
    release_at(key, now + TAP_HOLD_MS);
}

/* A hold arrives as value 1, repeats as 2, and 0 at the release. */
static void hold(int value, unsigned char key)
{
    if (value == 1)
        push(1, key);
    else if (value == 0)
        push(0, key);
}

void input_key(unsigned code, int value, const struct input_context *ctx, uint64_t now)
{
    (void)ctx;
    switch (code) {
    case DISC_PLAY: /* use in the game; select in menus; yes in a prompt */
        if (value == 1) {
            tap(KEY_USE, now);
            tap(KEY_ENTER, now);
            tap('y', now);
        }
        break;
    case DISC_PLAY_DOUBLE:
        if (value == 1)
            tap(KEY_NEXT_WEAPON, now);
        break;
    case DISC_PLAY_HOLD: /* fire for as long as it is held */
        hold(value, KEY_FIRE);
        break;
    case DISC_VOL_UP:
        if (value == 1)
            tap(KEY_UPARROW, now);
        break;
    case DISC_VOL_DOWN:
        if (value == 1)
            tap(KEY_DOWNARROW, now);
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
            tap(KEY_ESCAPE, now);
        break;
    default: /* Power hold (0x108) is the supervisor's: it ends the app */
        break;
    }
}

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

static void touch_tap(const struct input_context *ctx, uint64_t now)
{
    input_log("disc: tap %d,%d %s\n", touch.x0, touch.y0, touch.game ? "game" : ctx->menu ? "menu" : "screen");
    if (touch.game) {
        if (touch.y0 < VIEW_Y)
            tap(KEY_TAB, now);
        else /* the picture: doors, switches, and a respawn after death */
            tap(KEY_USE, now);
    } else if (ctx->menu && touch.y0 < MENU_UP_BELOW) {
        tap(KEY_UPARROW, now);
    } else if (ctx->menu && touch.y0 >= MENU_DOWN_FROM) {
        tap(KEY_DOWNARROW, now);
    } else { /* select; yes; and past the title or an intermission */
        tap(KEY_USE, now);
        tap(KEY_ENTER, now);
        tap('y', now);
    }
}

static void touch_frame(const struct input_context *ctx, uint64_t now)
{
    int x = PANEL - 1 - touch.raw_x, y = PANEL - 1 - touch.raw_y;
    if (touch.contact && !touch.down) {
        touch.down = 1;
        touch.x0 = touch.x = x;
        touch.y0 = touch.y = y;
        touch.t0 = now;
        touch.moved = 0;
        touch.game = ctx->game;
        touch.firing = touch.game && y >= VIEW_Y + DOOMGENERIC_RESY;
        if (touch.firing) {
            input_log("disc: fire %d,%d\n", x, y);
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
        if (touch.game && ctx->game) {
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
        if (!touch.moved && now - touch.t0 < TOUCH_TAP_MS)
            touch_tap(ctx, now);
    }
}

void input_touch(const struct event32 *e, const struct input_context *ctx, uint64_t now)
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
        touch_frame(ctx, now);
}

void input_release_due(uint64_t now)
{
    for (unsigned i = 0; i < later_count;) {
        if (later[i].due <= now) {
            push(0, later[i].key);
            later[i] = later[--later_count];
        } else {
            i++;
        }
    }
}

int input_pending(void)
{
    return head != tail;
}

int input_pop(int *pressed, unsigned char *key)
{
    if (head == tail)
        return 0;
    uint16_t item = queue[tail++ % QUEUE];
    *pressed = item >> 8;
    *key = item & 0xff;
    return 1;
}

/* Doom assigns, not adds, a mouse event's data2, and turns right by 8 * data2 angle units in
   that tic (a key turn is 640). Gentle near the anchor, quick at the edge: 30 px is 16,
   100 px 116. */
int input_turn(const struct input_context *ctx)
{
    if (!touch.down || !touch.game || touch.firing || !ctx->game)
        return 0;
    int dx = touch.x - touch.x0;
    int d = abs(dx) - TURN_DEAD;
    if (d <= 0)
        return 0;
    int amount = (d + d * d / 64) / 2;
    return dx > 0 ? amount : -amount;
}
