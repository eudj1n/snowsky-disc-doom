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
#define SLIDER_DELAY_MS 400 /* Vol+ or Vol- held on a slider: a step, then one every repeat */
#define SLIDER_REPEAT_MS 150

/* The player's key gestures on event0 (snowsky-disc-qemu emulator/docs/keys.md). */
enum {
    DISC_PLAY = 0xfa, DISC_PLAY_DOUBLE = 0x10d, DISC_PLAY_HOLD = 0x10c,
    DISC_VOL_UP = 0xfb, DISC_VOL_UP_DOUBLE = 0x10a, DISC_VOL_UP_HOLD = 0x107,
    DISC_VOL_DOWN = 0xfc, DISC_VOL_DOWN_DOUBLE = 0x10b, DISC_VOL_DOWN_HOLD = 0x106,
    DISC_POWER = 0x103, DISC_POWER_ON = 0x109, DISC_POWER_HOLD = 0x108,
};

/* Doom key events, pressed in bit 8. */
#define QUEUE 256
static uint16_t queue[QUEUE];
static unsigned head, tail;

/* Who holds each Doom key: a key is pressed when its first source takes it and released when
   its last one lets go, so lifting one finger never ends what a button still holds. */
enum {
    SRC_TAP = 1, /* a tap, until its release is due */
    SRC_PLAY = 2, /* Play held: fire */
    SRC_VOL_UP = 4, /* Vol+ held: strafe right */
    SRC_VOL_DOWN = 8, /* Vol- held: strafe left */
    SRC_TOUCH = 16, /* the finger: fire below the picture, or the stick's walk */
};
static uint8_t held[256];

/* Releases that wait until Doom has seen the press for a few tics. */
static struct { uint64_t due; unsigned char key; uint8_t source; } later[QUEUE];
static unsigned later_count;

/* One finger. In the game, a touch below the picture fires from touch-down until it lifts. On
   the picture and above it, a drag is a stick anchored where it began: up and down walk, left
   and right turn in proportion; a tap uses on the picture and opens the automap above it.
   Elsewhere (menus, title, intermission) a tap moves up or down or selects. A touch that has
   walked or turned is no longer a tap. */
static struct {
    int raw_x, raw_y, contact; /* as reported since the last SYN_REPORT */
    int down, x0, y0, x, y, moved, game, firing;
    int stale; /* the context changed under it: ignored until it lifts */
    uint64_t t0;
    unsigned char walking; /* KEY_UPARROW or KEY_DOWNARROW while held, else 0 */
} touch;

/* A button's hold (value 1, repeats as 2 about every 40 ms, then 0). What it does is fixed
   when it starts: a key in the game, a slider in a menu. */
struct button_hold {
    int active, stale, slider;
    unsigned char key; /* held in the game, else 0 */
    uint64_t next; /* the slider's next step */
};
static struct button_hold play_hold, up_hold, down_hold;

/* The context last seen; a change releases everything (observe). */
static struct input_context last;
static int seen;

void input_reset(void)
{
    head = tail = later_count = 0;
    memset(held, 0, sizeof held);
    memset(&touch, 0, sizeof touch);
    memset(&play_hold, 0, sizeof play_hold);
    memset(&up_hold, 0, sizeof up_hold);
    memset(&down_hold, 0, sizeof down_hold);
    seen = 0;
}

static void push(int pressed, unsigned char key)
{
    if (head - tail < QUEUE)
        queue[head++ % QUEUE] = (uint16_t)((pressed ? 0x100 : 0) | key);
}

static void take(unsigned char key, unsigned source)
{
    if (!held[key])
        push(1, key);
    held[key] |= source;
}

static void let_go(unsigned char key, unsigned source)
{
    if (!(held[key] & source))
        return;
    held[key] &= ~source;
    if (!held[key])
        push(0, key);
}

static void unschedule(unsigned char key, unsigned source)
{
    for (unsigned i = 0; i < later_count;)
        if (later[i].key == key && later[i].source == source)
            later[i] = later[--later_count];
        else
            i++;
}

static void let_go_at(unsigned char key, unsigned source, uint64_t due)
{
    unschedule(key, source);
    if (later_count < QUEUE) {
        later[later_count].due = due;
        later[later_count].key = key;
        later[later_count++].source = (uint8_t)source;
    }
}

/* A whole tap: pressed now, released after Doom has seen it for a few tics. Another tap of
   the same key before then is a fresh press. */
static void tap(unsigned char key, uint64_t now)
{
    if (held[key] & SRC_TAP) {
        unschedule(key, SRC_TAP);
        let_go(key, SRC_TAP);
    }
    take(key, SRC_TAP);
    let_go_at(key, SRC_TAP, now + TAP_HOLD_MS);
}

/* A character for a save's name: the menu reads only the press. */
static void type(unsigned char key)
{
    push(1, key);
    push(0, key);
}

/* Select, by context: `y` answers a question; typing, the name becomes the level's and Enter
   saves; Enter in a menu; use and Enter past the title, an intermission or a text screen. */
static void select_item(const struct input_context *ctx, uint64_t now)
{
    if (ctx->prompt) {
        tap('y', now);
    } else if (ctx->typing) {
        for (int i = 0; i < ctx->typed; i++)
            type(KEY_BACKSPACE);
        for (const char *c = ctx->level ? ctx->level : ""; *c; c++)
            type((unsigned char)*c);
        tap(KEY_ENTER, now);
    } else if (ctx->menu) {
        tap(KEY_ENTER, now);
    } else {
        tap(KEY_USE, now);
        tap(KEY_ENTER, now);
    }
}

/* Everything held is released, and the finger and any held button are ignored until they
   lift: what they meant belongs to the context that ended. */
static void release_all(void)
{
    for (int key = 0; key < 256; key++)
        if (held[key]) {
            held[key] = 0;
            push(0, (unsigned char)key);
        }
    later_count = 0;
    touch.walking = 0;
    touch.firing = 0;
    if (touch.down)
        touch.stale = 1;
    struct button_hold *holds[] = {&play_hold, &up_hold, &down_hold};
    for (int i = 0; i < 3; i++)
        if (holds[i]->active) {
            holds[i]->stale = 1;
            holds[i]->key = 0;
            holds[i]->slider = 0;
        }
}

/* Called with every context: the menu opening or closing, a question, typing, a level's
   start or end, a death or a respawn. */
static void observe(const struct input_context *ctx)
{
    if (seen && (ctx->game != last.game || ctx->menu != last.menu || ctx->dead != last.dead ||
                 ctx->prompt != last.prompt || ctx->typing != last.typing)) {
        input_log("disc: context game %d menu %d dead %d prompt %d typing %d\n", ctx->game, ctx->menu,
                  ctx->dead, ctx->prompt, ctx->typing);
        release_all();
    }
    last = *ctx;
    seen = 1;
}

/* A button hold: in the game it holds `game_key`; on a menu item (not a question, not typing)
   it steps `menu_key`, once at once, then every SLIDER_REPEAT_MS after SLIDER_DELAY_MS. */
static void button(struct button_hold *h, int value, unsigned source, unsigned char game_key,
                   unsigned char menu_key, const struct input_context *ctx, uint64_t now)
{
    if (value == 1) {
        if (h->key)
            let_go(h->key, source);
        memset(h, 0, sizeof *h);
        h->active = 1;
        if (ctx->game && game_key) {
            h->key = game_key;
            take(game_key, source);
        } else if (ctx->menu && !ctx->prompt && !ctx->typing && menu_key) {
            h->slider = 1;
            tap(menu_key, now);
            h->next = now + SLIDER_DELAY_MS;
        }
    } else if (value == 2) {
        if (h->active && !h->stale && h->slider && now >= h->next) {
            tap(menu_key, now);
            h->next = now + SLIDER_REPEAT_MS;
        }
    } else if (value == 0) {
        if (h->key)
            let_go(h->key, source);
        memset(h, 0, sizeof *h);
    }
}

void input_key(unsigned code, int value, const struct input_context *ctx, uint64_t now)
{
    observe(ctx);
    switch (code) {
    case DISC_PLAY: /* use in the game; select elsewhere */
        if (value == 1) {
            if (ctx->game)
                tap(KEY_USE, now);
            else
                select_item(ctx, now);
        }
        break;
    case DISC_PLAY_DOUBLE:
        if (value == 1 && ctx->game)
            tap(KEY_NEXT_WEAPON, now);
        break;
    case DISC_PLAY_HOLD: /* fire for as long as it is held */
        button(&play_hold, value, SRC_PLAY, KEY_FIRE, 0, ctx, now);
        break;
    case DISC_VOL_UP:
        if (value == 1)
            tap(KEY_UPARROW, now);
        break;
    case DISC_VOL_DOWN:
        if (value == 1)
            tap(KEY_DOWNARROW, now);
        break;
    case DISC_VOL_UP_HOLD: /* strafe right; a slider up */
        button(&up_hold, value, SRC_VOL_UP, KEY_STRAFE_R, KEY_RIGHTARROW, ctx, now);
        break;
    case DISC_VOL_DOWN_HOLD: /* strafe left; a slider down */
        button(&down_hold, value, SRC_VOL_DOWN, KEY_STRAFE_L, KEY_LEFTARROW, ctx, now);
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
        let_go(touch.walking, SRC_TOUCH);
    if (key)
        take(key, SRC_TOUCH);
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
        select_item(ctx, now);
    }
}

static void touch_frame(const struct input_context *ctx, uint64_t now)
{
    int x = PANEL - 1 - touch.raw_x, y = PANEL - 1 - touch.raw_y;
    if (touch.contact && !touch.down) {
        touch.down = 1;
        touch.stale = 0;
        touch.x0 = touch.x = x;
        touch.y0 = touch.y = y;
        touch.t0 = now;
        touch.moved = 0;
        touch.game = ctx->game;
        touch.firing = touch.game && y >= VIEW_Y + DOOMGENERIC_RESY;
        if (touch.firing) {
            input_log("disc: fire %d,%d\n", x, y);
            unschedule(KEY_FIRE, SRC_TOUCH);
            take(KEY_FIRE, SRC_TOUCH);
        }
    } else if (touch.contact) {
        if (touch.stale)
            return;
        touch.x = x;
        touch.y = y;
        if (touch.firing)
            return;
        int dx = abs(x - touch.x0), dy = abs(y - touch.y0);
        if (dx > TOUCH_SLOP || dy > TOUCH_SLOP || (touch.game && dx > TURN_DEAD))
            touch.moved = 1; /* it moved, or turned: no tap now */
        if (touch.game && ctx->game) {
            int d = y - touch.y0;
            walk(d < -STICK_DEAD ? KEY_UPARROW : d > STICK_DEAD ? KEY_DOWNARROW : 0);
        }
    } else if (touch.down) {
        touch.down = 0;
        if (touch.stale) {
            touch.stale = 0;
            return;
        }
        if (touch.firing) { /* a short touch still fires once: Doom must see it for a tic */
            touch.firing = 0;
            if (now >= touch.t0 + TAP_HOLD_MS)
                let_go(KEY_FIRE, SRC_TOUCH);
            else
                let_go_at(KEY_FIRE, SRC_TOUCH, touch.t0 + TAP_HOLD_MS);
            return;
        }
        walk(0);
        if (!touch.moved && now - touch.t0 < TOUCH_TAP_MS)
            touch_tap(ctx, now);
    }
}

void input_touch(const struct event32 *e, const struct input_context *ctx, uint64_t now)
{
    observe(ctx);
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
            unsigned char key = later[i].key;
            unsigned source = later[i].source;
            later[i] = later[--later_count];
            let_go(key, source);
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
    observe(ctx);
    if (!touch.down || touch.stale || !touch.game || touch.firing || !ctx->game)
        return 0;
    int dx = touch.x - touch.x0;
    int d = abs(dx) - TURN_DEAD;
    if (d <= 0)
        return 0;
    int amount = (d + d * d / 64) / 2;
    return dx > 0 ? amount : -amount;
}
