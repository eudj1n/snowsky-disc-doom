/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * src/input.c: the keys and touch as Doom's input, as docs/controls.md describes them.
 */
#include "../../src/input.c"
#include "test.h"

void input_log(const char *format, ...)
{
    (void)format;
}

static const struct input_context GAME = {.game = 1}, MENU = {.menu = 1}, SCREEN = {0};
static uint64_t now;

/* Doom's events since the last collect(). */
static struct { int pressed, key; } got[256];
static int n_got;

static void reset(void)
{
    input_reset();
    now = 1000;
    n_got = 0;
}

static void collect(void)
{
    int pressed;
    unsigned char key;
    n_got = 0;
    while (n_got < 256 && input_pop(&pressed, &key)) {
        got[n_got].pressed = pressed;
        got[n_got++].key = key;
    }
}

static int count(int pressed, int key)
{
    int n = 0;
    for (int i = 0; i < n_got; i++)
        n += got[i].pressed == pressed && got[i].key == key;
    return n;
}

static void wait_ms(unsigned ms)
{
    now += ms;
    input_release_due(now);
}

static void touch_event(uint16_t type, uint16_t code, int32_t value, const struct input_context *ctx)
{
    struct event32 e = {0, 0, type, code, value};
    input_touch(&e, ctx, now);
}

/* Logical coordinates, as the user sees them; the panel reports them rotated. */
static void at(int x, int y, const struct input_context *ctx)
{
    touch_event(EV_ABS, ABS_MT_POSITION_X, PANEL - 1 - x, ctx);
    touch_event(EV_ABS, ABS_MT_POSITION_Y, PANEL - 1 - y, ctx);
}

static void down(int x, int y, const struct input_context *ctx)
{
    touch_event(EV_ABS, ABS_MT_TRACKING_ID, 0, ctx);
    at(x, y, ctx);
    touch_event(EV_KEY, BTN_TOUCH, 1, ctx);
    touch_event(EV_SYN, 0, 0, ctx);
}

static void move(int x, int y, const struct input_context *ctx)
{
    at(x, y, ctx);
    touch_event(EV_SYN, 0, 0, ctx);
}

static void up(const struct input_context *ctx)
{
    touch_event(EV_ABS, ABS_MT_TRACKING_ID, -1, ctx);
    touch_event(EV_KEY, BTN_TOUCH, 0, ctx);
    touch_event(EV_SYN, 0, 0, ctx);
}

static void tap_at(int x, int y, const struct input_context *ctx)
{
    down(x, y, ctx);
    wait_ms(100);
    up(ctx);
}

static void play_selects_with_use_enter_and_y(void)
{
    reset();
    input_key(DISC_PLAY, 1, &GAME, now);
    input_key(DISC_PLAY, 0, &GAME, now);
    collect();
    CHECK_EQ(n_got, 3);
    CHECK_EQ(count(1, KEY_USE) + count(1, KEY_ENTER) + count(1, 'y'), 3);
    wait_ms(TAP_HOLD_MS - 1);
    CHECK(!input_pending());
    wait_ms(1);
    collect();
    CHECK_EQ(count(0, KEY_USE) + count(0, KEY_ENTER) + count(0, 'y'), 3);
}

static void play_double_is_the_next_weapon(void)
{
    reset();
    input_key(DISC_PLAY_DOUBLE, 1, &GAME, now);
    collect();
    CHECK_EQ(n_got, 1);
    CHECK_EQ(count(1, KEY_NEXT_WEAPON), 1);
}

static void play_hold_fires_until_released(void)
{
    reset();
    input_key(DISC_PLAY_HOLD, 1, &GAME, now);
    input_key(DISC_PLAY_HOLD, 2, &GAME, now);
    collect();
    CHECK_EQ(n_got, 1);
    CHECK_EQ(count(1, KEY_FIRE), 1);
    input_key(DISC_PLAY_HOLD, 0, &GAME, now);
    collect();
    CHECK_EQ(count(0, KEY_FIRE), 1);
}

static void volume_steps_and_strafes(void)
{
    reset();
    input_key(DISC_VOL_UP, 1, &GAME, now);
    input_key(DISC_VOL_DOWN, 1, &GAME, now);
    input_key(DISC_VOL_UP_HOLD, 1, &GAME, now);
    input_key(DISC_VOL_DOWN_HOLD, 1, &GAME, now);
    collect();
    CHECK_EQ(count(1, KEY_UPARROW), 1);
    CHECK_EQ(count(1, KEY_DOWNARROW), 1);
    CHECK_EQ(count(1, KEY_STRAFE_R), 1);
    CHECK_EQ(count(1, KEY_STRAFE_L), 1);
}

static void power_opens_the_menu_and_its_hold_is_the_supervisors(void)
{
    reset();
    input_key(DISC_POWER, 1, &GAME, now);
    input_key(DISC_POWER_HOLD, 1, &GAME, now);
    collect();
    CHECK_EQ(n_got, 1);
    CHECK_EQ(count(1, KEY_ESCAPE), 1);
}

static void a_tap_on_the_picture_uses_and_above_it_maps(void)
{
    reset();
    tap_at(180, 180, &GAME);
    collect();
    CHECK_EQ(n_got, 1);
    CHECK_EQ(count(1, KEY_USE), 1);
    tap_at(180, 40, &GAME);
    collect();
    CHECK_EQ(count(1, KEY_TAB), 1);
}

static void a_long_touch_is_not_a_tap(void)
{
    reset();
    down(180, 180, &GAME);
    wait_ms(TOUCH_TAP_MS);
    up(&GAME);
    collect();
    CHECK_EQ(n_got, 0);
}

static void below_the_picture_fires_from_touch_down(void)
{
    reset();
    down(180, 300, &GAME);
    collect();
    CHECK_EQ(n_got, 1);
    CHECK_EQ(count(1, KEY_FIRE), 1);
    move(140, 250, &GAME); /* moving that finger does nothing */
    CHECK_EQ(input_turn(&GAME), 0);
    collect();
    CHECK_EQ(n_got, 0);
    wait_ms(30);
    up(&GAME); /* a short touch: the release waits until Doom has seen the fire */
    wait_ms(TAP_HOLD_MS - 31);
    collect();
    CHECK_EQ(n_got, 0);
    wait_ms(1);
    collect();
    CHECK_EQ(count(0, KEY_FIRE), 1);
}

static void a_drag_walks_past_twelve_pixels(void)
{
    reset();
    down(180, 180, &GAME);
    move(180, 168, &GAME);
    collect();
    CHECK_EQ(n_got, 0);
    move(180, 167, &GAME);
    collect();
    CHECK_EQ(count(1, KEY_UPARROW), 1);
    move(180, 175, &GAME);
    collect();
    CHECK_EQ(count(0, KEY_UPARROW), 1);
    move(180, 193, &GAME);
    collect();
    CHECK_EQ(count(1, KEY_DOWNARROW), 1);
    up(&GAME);
    collect();
    CHECK_EQ(n_got, 1);
    CHECK_EQ(count(0, KEY_DOWNARROW), 1);
}

static void the_turn_grows_with_the_drag(void)
{
    reset();
    down(150, 150, &GAME);
    move(156, 150, &GAME);
    CHECK_EQ(input_turn(&GAME), 0);
    move(180, 150, &GAME);
    CHECK_EQ(input_turn(&GAME), 16);
    move(250, 150, &GAME);
    CHECK_EQ(input_turn(&GAME), 116);
    move(50, 150, &GAME);
    CHECK_EQ(input_turn(&GAME), -116);
    CHECK_EQ(input_turn(&MENU), 0); /* only in the game */
    up(&GAME);
    CHECK_EQ(input_turn(&GAME), 0);
}

/* Today a drag of 7-10 px turns and is still a tap (docs/controls-ux.md); v0.2.0's step 4
   removes the tap. */
static void a_small_drag_turns_and_still_taps(void)
{
    reset();
    down(180, 180, &GAME);
    move(188, 180, &GAME);
    CHECK(input_turn(&GAME) > 0);
    up(&GAME);
    collect();
    CHECK_EQ(count(1, KEY_USE), 1);
}

static void menu_taps_move_and_select(void)
{
    reset();
    tap_at(180, 100, &MENU);
    collect();
    CHECK_EQ(n_got, 1);
    CHECK_EQ(count(1, KEY_UPARROW), 1);
    wait_ms(TAP_HOLD_MS);
    tap_at(180, 250, &MENU);
    collect();
    CHECK_EQ(count(0, KEY_UPARROW), 1);
    CHECK_EQ(count(1, KEY_DOWNARROW), 1);
    wait_ms(TAP_HOLD_MS);
    tap_at(180, 180, &MENU);
    collect();
    CHECK_EQ(count(1, KEY_USE) + count(1, KEY_ENTER) + count(1, 'y'), 3);
}

static void a_tap_on_the_title_selects(void)
{
    reset();
    tap_at(180, 300, &SCREEN); /* the bottom band fires only in the game */
    collect();
    CHECK_EQ(count(1, KEY_FIRE), 0);
    CHECK_EQ(count(1, KEY_USE) + count(1, KEY_ENTER) + count(1, 'y'), 3);
}

/* Today the fire key has no owner: lifting the bottom-band finger ends Play's hold too
   (docs/controls-ux.md); v0.2.0's step 4 gives each action its sources. */
static void a_touch_release_ends_plays_fire(void)
{
    reset();
    input_key(DISC_PLAY_HOLD, 1, &GAME, now);
    down(180, 300, &GAME);
    up(&GAME);
    wait_ms(TAP_HOLD_MS);
    collect();
    CHECK_EQ(count(0, KEY_FIRE), 1);
}

int main(void)
{
    RUN(play_selects_with_use_enter_and_y);
    RUN(play_double_is_the_next_weapon);
    RUN(play_hold_fires_until_released);
    RUN(volume_steps_and_strafes);
    RUN(power_opens_the_menu_and_its_hold_is_the_supervisors);
    RUN(a_tap_on_the_picture_uses_and_above_it_maps);
    RUN(a_long_touch_is_not_a_tap);
    RUN(below_the_picture_fires_from_touch_down);
    RUN(a_drag_walks_past_twelve_pixels);
    RUN(the_turn_grows_with_the_drag);
    RUN(a_small_drag_turns_and_still_taps);
    RUN(menu_taps_move_and_select);
    RUN(a_tap_on_the_title_selects);
    RUN(a_touch_release_ends_plays_fire);
    return test_report("test_input");
}
