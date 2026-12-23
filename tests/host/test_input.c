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

static const struct input_context GAME = {.game = 1, .level = "E1M1"}, MENU = {.menu = 1, .level = "E1M1"},
                                  SCREEN = {0}, DEAD = {.game = 1, .dead = 1, .level = "E1M1"},
                                  PROMPT = {.menu = 1, .prompt = 1, .level = "E1M1"};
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

/* Only these events since the last collect(), in any order. */
static int only(int n)
{
    return n_got == n;
}

static void key(unsigned code, int value, const struct input_context *ctx)
{
    input_key(code, value, ctx, now);
}

/* ---- buttons ---- */

static void play_uses_in_the_game(void)
{
    reset();
    key(DISC_PLAY, 1, &GAME);
    key(DISC_PLAY, 0, &GAME);
    collect();
    CHECK(only(1));
    CHECK_EQ(count(1, KEY_USE), 1);
    wait_ms(TAP_HOLD_MS - 1);
    CHECK(!input_pending());
    wait_ms(1);
    collect();
    CHECK(only(1));
    CHECK_EQ(count(0, KEY_USE), 1);
}

static void play_selects_by_context(void)
{
    reset();
    key(DISC_PLAY, 1, &MENU); /* a menu item: Enter alone, no stray y */
    collect();
    CHECK(only(1));
    CHECK_EQ(count(1, KEY_ENTER), 1);
    reset();
    key(DISC_PLAY, 1, &PROMPT); /* a question: y */
    collect();
    CHECK(only(1));
    CHECK_EQ(count(1, 'y'), 1);
    reset();
    key(DISC_PLAY, 1, &SCREEN); /* the title, an intermission: use and Enter */
    collect();
    CHECK(only(2));
    CHECK_EQ(count(1, KEY_USE) + count(1, KEY_ENTER), 2);
}

static void typing_a_save_name_gives_the_levels_name(void)
{
    struct input_context typing = {.menu = 1, .typing = 1, .typed = 2, .level = "E1M3"};
    reset();
    key(DISC_PLAY, 1, &typing);
    collect();
    /* The old name out, the level's in, then Enter: presses in this order. */
    const unsigned char want[] = {KEY_BACKSPACE, KEY_BACKSPACE, 'E', '1', 'M', '3', KEY_ENTER};
    int k = 0;
    for (int i = 0; i < n_got; i++)
        if (got[i].pressed) {
            CHECK(k < 7 && got[i].key == want[k]);
            k++;
        }
    CHECK_EQ(k, 7);
    CHECK_EQ(count(1, 'y'), 0);
}

static void play_double_is_the_next_weapon_in_the_game(void)
{
    reset();
    key(DISC_PLAY_DOUBLE, 1, &GAME);
    collect();
    CHECK(only(1));
    CHECK_EQ(count(1, KEY_NEXT_WEAPON), 1);
    reset();
    key(DISC_PLAY_DOUBLE, 1, &MENU);
    collect();
    CHECK(only(0));
}

static void play_hold_fires_until_released(void)
{
    reset();
    key(DISC_PLAY_HOLD, 1, &GAME);
    key(DISC_PLAY_HOLD, 2, &GAME);
    collect();
    CHECK(only(1));
    CHECK_EQ(count(1, KEY_FIRE), 1);
    key(DISC_PLAY_HOLD, 0, &GAME);
    collect();
    CHECK(only(1));
    CHECK_EQ(count(0, KEY_FIRE), 1);
}

static void volume_steps_and_strafes(void)
{
    reset();
    key(DISC_VOL_UP, 1, &GAME);
    key(DISC_VOL_DOWN, 1, &GAME);
    key(DISC_VOL_UP_HOLD, 1, &GAME);
    key(DISC_VOL_DOWN_HOLD, 1, &GAME);
    collect();
    CHECK_EQ(count(1, KEY_UPARROW), 1);
    CHECK_EQ(count(1, KEY_DOWNARROW), 1);
    CHECK_EQ(count(1, KEY_STRAFE_R), 1);
    CHECK_EQ(count(1, KEY_STRAFE_L), 1);
    key(DISC_VOL_UP_HOLD, 0, &GAME);
    key(DISC_VOL_DOWN_HOLD, 0, &GAME);
    collect();
    CHECK_EQ(count(0, KEY_STRAFE_R) + count(0, KEY_STRAFE_L), 2);
}

/* Vol+ or Vol- held on a menu item: right or left at once, then every repeat interval. */
static void volume_held_moves_a_slider_both_ways(void)
{
    reset();
    key(DISC_VOL_DOWN_HOLD, 1, &MENU);
    collect();
    CHECK(only(1));
    CHECK_EQ(count(1, KEY_LEFTARROW), 1);
    int steps = 1;
    for (int t = 40; t <= 1000; t += 40) { /* the player repeats about every 40 ms */
        wait_ms(40);
        key(DISC_VOL_DOWN_HOLD, 2, &MENU);
        collect();
        steps += count(1, KEY_LEFTARROW);
    }
    key(DISC_VOL_DOWN_HOLD, 0, &MENU);
    /* At 0, then from SLIDER_DELAY_MS every SLIDER_REPEAT_MS: 400, 560, 720, 880 (40 ms ticks). */
    CHECK_EQ(steps, 5);
    reset();
    key(DISC_VOL_UP_HOLD, 1, &MENU);
    collect();
    CHECK_EQ(count(1, KEY_RIGHTARROW), 1);
    reset();
    key(DISC_VOL_UP_HOLD, 1, &PROMPT); /* not on a question */
    collect();
    CHECK(only(0));
}

static void power_opens_the_menu_and_its_hold_is_the_supervisors(void)
{
    reset();
    key(DISC_POWER, 1, &GAME);
    key(DISC_POWER_HOLD, 1, &GAME);
    collect();
    CHECK(only(1));
    CHECK_EQ(count(1, KEY_ESCAPE), 1);
}

/* ---- touch ---- */

static void a_tap_on_the_picture_uses_and_above_it_maps(void)
{
    reset();
    tap_at(180, 180, &GAME);
    collect();
    CHECK(only(1));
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
    CHECK(only(0));
}

static void below_the_picture_fires_from_touch_down(void)
{
    reset();
    down(180, 300, &GAME);
    collect();
    CHECK(only(1));
    CHECK_EQ(count(1, KEY_FIRE), 1);
    move(140, 250, &GAME); /* moving that finger does nothing */
    CHECK_EQ(input_turn(&GAME), 0);
    collect();
    CHECK(only(0));
    wait_ms(30);
    up(&GAME); /* a short touch: the release waits until Doom has seen the fire */
    wait_ms(TAP_HOLD_MS - 31);
    collect();
    CHECK(only(0));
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
    CHECK(only(0));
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
    CHECK(only(1));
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
    up(&GAME);
    CHECK_EQ(input_turn(&GAME), 0);
}

/* Fixed in v0.1.1: a drag of 7-10 px turned and was still a tap on release. */
static void a_touch_that_turned_is_not_a_tap(void)
{
    reset();
    down(180, 180, &GAME);
    move(188, 180, &GAME);
    CHECK(input_turn(&GAME) > 0);
    move(181, 180, &GAME); /* back near the anchor: still no tap */
    up(&GAME);
    collect();
    CHECK(only(0));
}

static void a_small_drag_in_a_menu_still_selects(void)
{
    reset();
    down(180, 180, &MENU);
    move(188, 180, &MENU); /* no turning in a menu: within the tap's slop */
    up(&MENU);
    collect();
    CHECK_EQ(count(1, KEY_ENTER), 1);
}

static void menu_taps_move_and_select(void)
{
    reset();
    tap_at(180, 100, &MENU);
    collect();
    CHECK(only(1));
    CHECK_EQ(count(1, KEY_UPARROW), 1);
    wait_ms(TAP_HOLD_MS);
    tap_at(180, 250, &MENU);
    collect();
    CHECK_EQ(count(0, KEY_UPARROW), 1);
    CHECK_EQ(count(1, KEY_DOWNARROW), 1);
    wait_ms(TAP_HOLD_MS);
    tap_at(180, 180, &MENU);
    collect();
    CHECK_EQ(count(1, KEY_ENTER), 1);
    CHECK_EQ(count(1, KEY_USE) + count(1, 'y'), 0);
    tap_at(180, 180, &PROMPT);
    collect();
    CHECK_EQ(count(1, 'y'), 1);
}

static void a_tap_on_the_title_selects(void)
{
    reset();
    tap_at(180, 300, &SCREEN); /* the bottom band fires only in the game */
    collect();
    CHECK_EQ(count(1, KEY_FIRE), 0);
    CHECK_EQ(count(1, KEY_USE) + count(1, KEY_ENTER), 2);
    CHECK_EQ(count(1, 'y'), 0);
}

/* ---- sources: an action ends when its last holder lets go ---- */

/* Fixed in v0.1.1: lifting the bottom-band finger ended Play's hold too. */
static void a_touch_release_keeps_plays_fire(void)
{
    reset();
    key(DISC_PLAY_HOLD, 1, &GAME);
    down(180, 300, &GAME);
    up(&GAME);
    wait_ms(TAP_HOLD_MS);
    collect();
    CHECK(only(1));
    CHECK_EQ(count(1, KEY_FIRE), 1); /* Play's press; the finger added none */
    key(DISC_PLAY_HOLD, 0, &GAME);
    collect();
    CHECK(only(1));
    CHECK_EQ(count(0, KEY_FIRE), 1);
}

static void plays_release_keeps_the_fingers_fire(void)
{
    reset();
    down(180, 300, &GAME);
    key(DISC_PLAY_HOLD, 1, &GAME);
    key(DISC_PLAY_HOLD, 0, &GAME);
    collect();
    CHECK_EQ(count(0, KEY_FIRE), 0);
    wait_ms(500);
    up(&GAME);
    collect();
    CHECK_EQ(count(0, KEY_FIRE), 1);
}

static void a_volume_step_keeps_the_sticks_walk(void)
{
    reset();
    down(180, 180, &GAME);
    move(180, 150, &GAME);
    key(DISC_VOL_UP, 1, &GAME); /* the same key as the stick's walk */
    wait_ms(TAP_HOLD_MS);
    collect();
    CHECK_EQ(count(1, KEY_UPARROW), 1);
    CHECK_EQ(count(0, KEY_UPARROW), 0);
    up(&GAME);
    collect();
    CHECK_EQ(count(0, KEY_UPARROW), 1);
}

static void a_second_tap_is_a_fresh_press(void)
{
    reset();
    key(DISC_PLAY, 1, &GAME);
    wait_ms(20);
    key(DISC_PLAY, 1, &GAME);
    collect();
    CHECK_EQ(count(1, KEY_USE), 2);
    CHECK_EQ(count(0, KEY_USE), 1);
    wait_ms(TAP_HOLD_MS);
    collect();
    CHECK_EQ(count(0, KEY_USE), 1);
}

/* ---- a change of context releases everything ---- */

static void opening_the_menu_releases_the_walk_and_ignores_the_finger(void)
{
    reset();
    down(180, 180, &GAME);
    move(180, 150, &GAME);
    collect();
    CHECK_EQ(count(1, KEY_UPARROW), 1);
    CHECK_EQ(input_turn(&MENU), 0); /* the menu opened: seen every tic */
    collect();
    CHECK(only(1));
    CHECK_EQ(count(0, KEY_UPARROW), 1);
    move(180, 120, &MENU); /* the same finger moves on */
    up(&MENU); /* and lifts: no tap in the menu */
    collect();
    CHECK(only(0));
    tap_at(180, 250, &MENU); /* the next touch works */
    collect();
    CHECK_EQ(count(1, KEY_DOWNARROW), 1);
}

static void a_death_releases_the_fire_and_the_held_button(void)
{
    reset();
    key(DISC_PLAY_HOLD, 1, &GAME);
    key(DISC_VOL_UP_HOLD, 1, &GAME);
    collect();
    CHECK_EQ(count(1, KEY_FIRE) + count(1, KEY_STRAFE_R), 2);
    CHECK_EQ(input_turn(&DEAD), 0);
    collect();
    CHECK(only(2));
    CHECK_EQ(count(0, KEY_FIRE) + count(0, KEY_STRAFE_R), 2);
    key(DISC_PLAY_HOLD, 2, &DEAD); /* the rest of those holds counts for nothing */
    key(DISC_PLAY_HOLD, 0, &DEAD);
    key(DISC_VOL_UP_HOLD, 0, &DEAD);
    collect();
    CHECK(only(0));
    tap_at(180, 180, &DEAD); /* a tap on the picture respawns */
    collect();
    CHECK_EQ(count(1, KEY_USE), 1);
}

static void a_held_slider_stops_when_the_menu_closes(void)
{
    reset();
    key(DISC_VOL_UP_HOLD, 1, &MENU);
    collect();
    CHECK_EQ(count(1, KEY_RIGHTARROW), 1);
    wait_ms(TAP_HOLD_MS);
    collect();
    for (int i = 0; i < 20; i++) { /* the menu closed: the same hold turns nothing */
        wait_ms(40);
        key(DISC_VOL_UP_HOLD, 2, &GAME);
    }
    collect();
    CHECK_EQ(count(1, KEY_RIGHTARROW) + count(1, KEY_STRAFE_R), 0);
    key(DISC_VOL_UP_HOLD, 0, &GAME);
    key(DISC_VOL_UP_HOLD, 1, &GAME); /* a new hold strafes */
    collect();
    CHECK_EQ(count(1, KEY_STRAFE_R), 1);
}

int main(void)
{
    RUN(play_uses_in_the_game);
    RUN(play_selects_by_context);
    RUN(typing_a_save_name_gives_the_levels_name);
    RUN(play_double_is_the_next_weapon_in_the_game);
    RUN(play_hold_fires_until_released);
    RUN(volume_steps_and_strafes);
    RUN(volume_held_moves_a_slider_both_ways);
    RUN(power_opens_the_menu_and_its_hold_is_the_supervisors);
    RUN(a_tap_on_the_picture_uses_and_above_it_maps);
    RUN(a_long_touch_is_not_a_tap);
    RUN(below_the_picture_fires_from_touch_down);
    RUN(a_drag_walks_past_twelve_pixels);
    RUN(the_turn_grows_with_the_drag);
    RUN(a_touch_that_turned_is_not_a_tap);
    RUN(a_small_drag_in_a_menu_still_selects);
    RUN(menu_taps_move_and_select);
    RUN(a_tap_on_the_title_selects);
    RUN(a_touch_release_keeps_plays_fire);
    RUN(plays_release_keeps_the_fingers_fire);
    RUN(a_volume_step_keeps_the_sticks_walk);
    RUN(a_second_tap_is_a_fresh_press);
    RUN(opening_the_menu_releases_the_walk_and_ignores_the_finger);
    RUN(a_death_releases_the_fire_and_the_held_button);
    RUN(a_held_slider_stops_when_the_menu_closes);
    return test_report("test_input");
}
