/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef DISC_OPL_H
#define DISC_OPL_H

#include <stdint.h>

/* Called by the mixer thread: the next `frames` of OPL output, interleaved stereo at
   DISC_AUDIO_RATE, with the music's timed events run at their samples. Returns 0, leaving
   `out` alone, while no OPL is open. */
int disc_opl_render(int16_t *out, unsigned frames);

/* Called by the mixer thread once the output has failed: `frames` of the music's time pass,
   and its events run, with no sound made. */
void disc_opl_tick(unsigned frames);

/* Set by src/i_sound_disc.c: non-zero while its mixer thread runs. OPL_Init's detection
   waits on that thread, so without it there is no OPL. */
int disc_sound_mixing(void);

#endif
