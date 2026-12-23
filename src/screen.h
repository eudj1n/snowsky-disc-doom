/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The round panel and the picture's place on it, in logical pixels: what the user sees,
 * 0..359 from the top left. The panel is mounted upside down, so the framebuffer and the
 * touch panel both see these rotated by 180 degrees.
 */
#ifndef DISC_SCREEN_H
#define DISC_SCREEN_H

#define PANEL 360
#define VIEW_X ((PANEL - DOOMGENERIC_RESX) / 2) /* the picture's left edge */
#define VIEW_Y ((PANEL - DOOMGENERIC_RESY) / 2) /* its top edge */

#include <stddef.h>
#include <stdint.h>

/* The page that counts as shown when the app starts, 0 or 1: each frame then goes to the
   other one, so the app draws only to pages 0 and 1. Stock shows 0 or 1; from another page
   the first frame goes to 0. */
int screen_start_page(unsigned yoffset, unsigned yres);

/* The picture (DOOMGENERIC_RESX x DOOMGENERIC_RESY, XRGB) into one page, rotated by 180
   degrees for the panel. Only the picture's rows and columns are written. */
void screen_draw(uint8_t *page, size_t line_length, const uint32_t *picture);

#endif
