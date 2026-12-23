/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * src/screen.c: the pages the app draws to and the picture's place on them. The framebuffer
 * here has exactly two pages, so AddressSanitizer stops a draw past them.
 */
#include <string.h>

#include "../../src/screen.c"
#include "test.h"

#define LINE (PANEL * 4 + 64) /* bytes per row, wider than the panel as a driver may make it */
#define PAGE ((size_t)PANEL * LINE)

static uint32_t picture[DOOMGENERIC_RESX * DOOMGENERIC_RESY];

static uint32_t pixel(const uint8_t *page, int x, int y)
{
    return ((const uint32_t *)(page + (size_t)y * LINE))[x];
}

/* DG_DrawFrame's sequence from a start on `shown`: the pages of the first four frames. */
static void pages_from(unsigned shown, int expected_first)
{
    uint8_t *fb = calloc(2, PAGE);
    int page = screen_start_page(shown * PANEL, PANEL);
    for (int frame = 0; frame < 4; frame++) {
        page ^= 1;
        CHECK(page == 0 || page == 1);
        if (frame == 0)
            CHECK_EQ(page, expected_first);
        screen_draw(fb + (size_t)page * PAGE, LINE, picture);
    }
    free(fb);
}

static void frames_go_to_the_page_not_shown(void)
{
    pages_from(0, 1);
    pages_from(1, 0);
}

static void a_start_on_page_2_draws_to_pages_0_and_1(void)
{
    pages_from(2, 0);
}

static void the_picture_is_rotated_into_the_middle(void)
{
    for (int i = 0; i < DOOMGENERIC_RESX * DOOMGENERIC_RESY; i++)
        picture[i] = 0x01000000u | (uint32_t)i;
    uint8_t *page = calloc(1, PAGE);
    screen_draw(page, LINE, picture);
    /* The picture's top left is the panel's bottom right, as the panel is upside down. */
    CHECK_EQ(pixel(page, PANEL - 1 - VIEW_X, PANEL - 1 - VIEW_Y), picture[0]);
    CHECK_EQ(pixel(page, VIEW_X, PANEL - 1 - VIEW_Y), picture[DOOMGENERIC_RESX - 1]);
    CHECK_EQ(pixel(page, PANEL - 1 - VIEW_X, VIEW_Y), picture[(DOOMGENERIC_RESY - 1) * DOOMGENERIC_RESX]);
    CHECK_EQ(pixel(page, VIEW_X, VIEW_Y), picture[DOOMGENERIC_RESX * DOOMGENERIC_RESY - 1]);
    /* Nothing outside the picture. */
    int outside = 0;
    for (int y = 0; y < PANEL; y++)
        for (int x = 0; x < PANEL; x++) {
            int in = x >= VIEW_X && x < VIEW_X + DOOMGENERIC_RESX && y >= VIEW_Y && y < VIEW_Y + DOOMGENERIC_RESY;
            if (!in && pixel(page, x, y))
                outside++;
        }
    CHECK_EQ(outside, 0);
    free(page);
}

int main(void)
{
    RUN(frames_go_to_the_page_not_shown);
    RUN(a_start_on_page_2_draws_to_pages_0_and_1);
    RUN(the_picture_is_rotated_into_the_middle);
    return test_report("test_screen");
}
