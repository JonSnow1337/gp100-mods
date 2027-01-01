#ifndef GP100_UI_TEST_H
#define GP100_UI_TEST_H
/* Looks at a drawn screen: how many pixels of a part have a color, or differ from an earlier picture. */
#include "ui/render/smooth_text.h"
#include "ui/ui_geometry.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static inline int ui_count(const uint16_t *pixels, int x, int y, int width, int height, uint16_t color)
{
    int count = 0;
    for (int j = y; j < y + height; ++j)
        for (int i = x; i < x + width; ++i) count += pixels[j * (int)GP100_UI_LOGICAL_WIDTH + i] == color;
    return count;
}

static inline int ui_changed(const uint16_t *pixels, const uint16_t *before, int x, int y, int width, int height)
{
    int count = 0;
    for (int j = y; j < y + height; ++j)
        for (int i = x; i < x + width; ++i)
            count += pixels[j * (int)GP100_UI_LOGICAL_WIDTH + i] != before[j * (int)GP100_UI_LOGICAL_WIDTH + i];
    return count;
}

/* The text stands there in this color: the font has hard edges, so writing it again changes nothing. */
static inline bool ui_says(const uint16_t *pixels, const gp100_smooth_font_t *font, int x, int y, int width,
                           gp100_smooth_align_t align, const char *text, uint16_t color)
{
    static uint16_t again[GP100_UI_LOGICAL_WIDTH * GP100_UI_LOGICAL_HEIGHT];
    gp100_display_canvas_t canvas;
    memcpy(again, pixels, sizeof(again));
    if (!gp100_display_canvas_init(&canvas, again, GP100_UI_LOGICAL_WIDTH, GP100_UI_LOGICAL_HEIGHT, GP100_UI_LOGICAL_WIDTH)) return false;
    (void)gp100_smooth_text(&canvas, font, x, y, text, width, align, color);
    return memcmp(again, pixels, sizeof(again)) == 0;
}

#endif
