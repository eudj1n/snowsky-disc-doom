/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The player's keys and touch turned into Doom's key events and mouse turns
 * (docs/controls.md). Nothing here reads a device, the engine or the clock: the caller passes
 * the events, the game's context and the time, so tests on the host can drive it
 * (tests/host/test_input.c). Each Doom key is pressed while any source holds it (a tap, a
 * held button, the finger) and released when the last one lets go.
 */
#ifndef DISC_INPUT_H
#define DISC_INPUT_H

#include <stdint.h>

/* The 4.4 kernel's input_event: musl's time_t is 64-bit, so read 16-byte records. */
struct event32 {
    int32_t sec, usec;
    uint16_t type, code;
    int32_t value;
};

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

/* Where the game is, as the caller reads it from the engine. A change in any of the first
   five releases everything held, and the finger and held buttons count for nothing until
   they lift. */
struct input_context {
    int game; /* a level is being played: no menu, not the title's demo */
    int menu; /* Doom's menu is open */
    int dead; /* in the game, the player is dead */
    int prompt; /* the menu asks a yes/no question */
    int typing; /* the menu takes a save's name */
    int typed; /* that name's length so far */
    const char *level; /* the level's name, E1M1 or MAP01: a save's name */
};

#define KEY_NEXT_WEAPON ']' /* unbound in Doom; ours for key_nextweapon */

void input_reset(void);
/* An event0 key: EV_KEY's code and value (1 press, 2 repeat, 0 release). */
void input_key(unsigned code, int value, const struct input_context *ctx, uint64_t now);
/* An event1 event; a frame is handled at its SYN_REPORT. */
void input_touch(const struct event32 *e, const struct input_context *ctx, uint64_t now);
/* Queue the releases of taps that are due. */
void input_release_due(uint64_t now);
/* The next Doom key event: 1 and the event, or 0 when none waits. */
int input_pop(int *pressed, unsigned char *key);
int input_pending(void);
/* The turn for this I_GetEvent, as a mouse event's data2; 0 for none. Called every tic, it
   also sees a context change that comes with no event. */
int input_turn(const struct input_context *ctx);

/* Defined by the caller: a line for doom.log. */
void input_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

#endif
