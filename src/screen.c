/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The picture on the panel: which page to draw, and the drawing (screen.h).
 */
#include "screen.h"

int screen_start_page(unsigned yoffset, unsigned yres)
{
    return yres && yoffset / yres == 0 ? 0 : 1;
}

void screen_draw(uint8_t *page, size_t line_length, const uint32_t *picture)
{
    for (int y = 0; y < DOOMGENERIC_RESY; y++) {
        const uint32_t *src = picture + y * DOOMGENERIC_RESX;
        uint32_t *dst = (uint32_t *)(page + (size_t)(PANEL - 1 - (VIEW_Y + y)) * line_length) + (PANEL - 1 - VIEW_X);
        for (int x = 0; x < DOOMGENERIC_RESX; x++)
            *dst-- = src[x];
    }
}
