#ifndef GP100_SETTING_ICONS_H
#define GP100_SETTING_ICONS_H

#include "ui_kit.h"

/* The first 13 are the entries of the Global menu, in its order. */
typedef enum gp100_setting_icon {
    GP100_ICON_JACK, GP100_ICON_TAP, GP100_ICON_TEMPO, GP100_ICON_EXPRESSION, GP100_ICON_USB, GP100_ICON_FOOTSWITCH, GP100_ICON_EQ,
    GP100_ICON_LIMITER, GP100_ICON_PRESETS, GP100_ICON_RESET, GP100_ICON_EDITING, GP100_ICON_GUIDE, GP100_ICON_ABOUT,
    GP100_ICON_CALIBRATE, GP100_ICON_CAR
} gp100_setting_icon_t;

/* About 44 x 44 pixels at scale 1. `behind` is the color under the picture. */
void gp100_setting_icon_draw(const gp100_kit_t *k, gp100_setting_icon_t icon, float x, float y, float scale, uint16_t color,
                             uint16_t light, uint16_t behind);
/* An expression pedal seen from the side: tilt -1 = heel down, +1 = toe down. */
void gp100_pedal_side_draw(const gp100_kit_t *k, float x, float y, float scale, float tilt, uint16_t color, uint16_t light);

#endif
