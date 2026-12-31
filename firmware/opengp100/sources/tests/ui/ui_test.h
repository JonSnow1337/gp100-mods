#ifndef GP100_UI_TEST_H
#define GP100_UI_TEST_H
/* Looks at a drawn screen: how many pixels of a part have a color, or differ from an earlier picture. */
#include "ui/ui_geometry.h"

#include <stdint.h>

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

#endif
