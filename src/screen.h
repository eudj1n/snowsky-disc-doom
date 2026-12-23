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

#endif
