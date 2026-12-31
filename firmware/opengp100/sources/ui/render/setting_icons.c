#include "setting_icons.h"

#include <math.h>

typedef struct pen {
    gp100_display_canvas_t *c;
    float x, y, s;
} pen_t;

static void line(const pen_t *p, float x0, float y0, float x1, float y1, float width, uint16_t color)
{
    const float w = width * p->s;
    gp100_thick_line(p->c, p->x + x0 * p->s, p->y + y0 * p->s, p->x + x1 * p->s, p->y + y1 * p->s, w < 1.0f ? 1.0f : w, color, 255u);
}

static void box(const pen_t *p, float x, float y, float width, float height, float radius, float outline, uint16_t color)
{
    gp100_round_box(p->c, p->x + x * p->s, p->y + y * p->s, width * p->s, height * p->s, radius * p->s,
                    outline > 0.0f && outline * p->s < 1.0f ? 1.0f : outline * p->s, color, 255u);
}

static void disc(const pen_t *p, float x, float y, float radius, uint16_t color)
{
    gp100_disc(p->c, p->x + x * p->s, p->y + y * p->s, radius * p->s, color, 255u);
}

static void ring(const pen_t *p, float x, float y, float radius, float width, uint16_t color)
{
    box(p, x - radius, y - radius, 2.0f * radius, 2.0f * radius, radius, width, color);
}

void gp100_pedal_side_draw(const gp100_kit_t *k, float x, float y, float scale, float tilt, uint16_t color, uint16_t light)
{
    const pen_t p = {k->c, x, y, scale};
    const float rise = tilt * 7.0f;
    line(&p, -18.0f, 15.0f, 18.0f, 15.0f, 5.0f, gp100_mix(color, k->bg, 120u));
    line(&p, -6.0f, 14.0f, 0.0f, 2.0f, 4.0f, gp100_mix(color, k->bg, 120u));
    line(&p, 6.0f, 14.0f, 0.0f, 2.0f, 4.0f, gp100_mix(color, k->bg, 120u));
    line(&p, -20.0f, 0.0f + rise, 20.0f, 0.0f - rise, 7.0f, color);         /* heel left, toe right */
    for (int i = -2; i <= 2; ++i) {
        const float at = (float)i * 7.0f, height = -at / 20.0f * rise;
        line(&p, at - 1.0f, height - 4.0f, at + 1.0f, height - 4.0f, 1.6f, light);
    }
}

void gp100_setting_icon_draw(const gp100_kit_t *k, gp100_setting_icon_t icon, float x, float y, float scale, uint16_t color,
                             uint16_t light, uint16_t behind)
{
    const pen_t pen = {k->c, x, y, scale};
    const pen_t *p = &pen;
    const uint16_t dark = gp100_mix(color, behind, 130u);

    switch (icon) {
    case GP100_ICON_JACK:                               /* a plug with its cable */
        line(p, 16.0f, -17.0f, 7.0f, -8.0f, 4.0f, light);
        line(p, 18.5f, -19.5f, 19.0f, -20.0f, 5.0f, light);
        line(p, 7.0f, -8.0f, 3.0f, -4.0f, 8.0f, gp100_mix(light, behind, 90u));
        line(p, 2.0f, -3.0f, -9.0f, 8.0f, 13.0f, color);
        line(p, -12.0f, 11.0f, -15.0f, 14.0f, 6.0f, dark);
        line(p, -15.0f, 14.0f, -20.0f, 20.0f, 3.0f, light);
        break;
    case GP100_ICON_TAP:                                /* a foot tapping: rings around a button */
        ring(p, 0.0f, 2.0f, 20.0f, 1.6f, dark);
        ring(p, 0.0f, 2.0f, 14.5f, 2.2f, color);
        disc(p, 0.0f, 2.0f, 9.0f, color);
        disc(p, 0.0f, 2.0f, 5.5f, light);
        break;
    case GP100_ICON_TEMPO:                              /* a metronome */
        line(p, -6.0f, -19.0f, -14.0f, 17.0f, 3.0f, color);
        line(p, 6.0f, -19.0f, 14.0f, 17.0f, 3.0f, color);
        line(p, -6.0f, -19.0f, 6.0f, -19.0f, 3.0f, color);
        box(p, -15.5f, 9.0f, 31.0f, 10.0f, 2.5f, 0.0f, color);
        line(p, 0.0f, 9.0f, 11.0f, -15.0f, 2.2f, light);
        disc(p, 6.6f, -5.5f, 4.0f, light);
        break;
    case GP100_ICON_EXPRESSION:
        gp100_pedal_side_draw(k, x, y, scale, 0.8f, color, light);
        break;
    case GP100_ICON_USB:                                /* the USB trident */
        line(p, 0.0f, 17.0f, 0.0f, -15.0f, 3.0f, color);
        line(p, 0.0f, 9.0f, -11.0f, 1.0f, 3.0f, color);
        line(p, -11.0f, 1.0f, -11.0f, -5.0f, 3.0f, color);
        line(p, 0.0f, 4.0f, 11.0f, -4.0f, 3.0f, color);
        line(p, 11.0f, -4.0f, 11.0f, -8.0f, 3.0f, color);
        disc(p, 0.0f, 17.0f, 4.5f, light);
        disc(p, -11.0f, -6.0f, 3.8f, light);
        box(p, 7.5f, -13.0f, 7.0f, 7.0f, 1.0f, 0.0f, light);
        line(p, 0.0f, -20.0f, -4.0f, -13.5f, 2.6f, light);
        line(p, 0.0f, -20.0f, 4.0f, -13.5f, 2.6f, light);
        line(p, -4.0f, -13.5f, 4.0f, -13.5f, 2.6f, light);
        break;
    case GP100_ICON_FOOTSWITCH:                         /* two switches on a plate */
        box(p, -21.0f, -12.0f, 42.0f, 26.0f, 5.0f, 0.0f, color);
        for (int side = -1; side <= 1; side += 2) {
            disc(p, (float)side * 10.0f, 1.0f, 8.0f, dark);
            disc(p, (float)side * 10.0f, 1.0f, 5.5f, light);
            line(p, (float)side * 10.0f - 2.5f, 1.0f, (float)side * 10.0f + 2.5f, 1.0f, 1.6f, dark);
        }
        line(p, 10.0f, -1.5f, 10.0f, 3.5f, 1.6f, dark);
        break;
    case GP100_ICON_EQ: {                               /* four faders */
        static const float at[4] = {-6.0f, 7.0f, -1.0f, -10.0f};
        for (int i = 0; i < 4; ++i) {
            const float column = -16.5f + 11.0f * (float)i;
            line(p, column, -18.0f, column, 18.0f, 2.4f, dark);
            line(p, column, at[i], column, 18.0f, 2.4f, color);
            box(p, column - 4.5f, at[i] - 3.0f, 9.0f, 6.0f, 2.0f, 0.0f, light);
        }
        break;
    }
    case GP100_ICON_LIMITER: {                          /* a wave under a ceiling */
        line(p, -20.0f, -10.0f, 20.0f, -10.0f, 2.2f, light);
        line(p, -20.0f, 14.0f, 20.0f, 14.0f, 2.2f, light);
        float before = 0.0f;
        for (int i = -10; i <= 10; ++i) {
            float now = 15.0f * sinf((float)i * 0.63f);
            now = now > 8.5f ? 8.5f : now < -8.5f ? -8.5f : now;
            if (i > -10) line(p, (float)(i - 1) * 2.0f, 2.0f + before, (float)i * 2.0f, 2.0f + now, 3.0f, color);
            before = now;
        }
        break;
    }
    case GP100_ICON_PRESETS:                            /* a stack of cards with an arrow each way */
        for (int i = 0; i < 3; ++i) {
            box(p, -20.0f, -17.0f + 12.0f * (float)i, 27.0f, 9.5f, 2.5f, 0.0f, i == 1 ? light : color);
        }
        line(p, 15.0f, -14.0f, 15.0f, 14.0f, 2.6f, color);
        line(p, 15.0f, -16.0f, 10.5f, -10.5f, 2.6f, color);
        line(p, 15.0f, -16.0f, 19.5f, -10.5f, 2.6f, color);
        line(p, 15.0f, 16.0f, 10.5f, 10.5f, 2.6f, color);
        line(p, 15.0f, 16.0f, 19.5f, 10.5f, 2.6f, color);
        break;
    case GP100_ICON_RESET:                              /* an arrow in a circle */
        gp100_gauge(k->c, x, y + scale, 17.0f * scale, 3.6f * scale, 0.0f, 0.86f, color);
        line(p, 16.0f, -12.0f, 15.0f, -2.0f, 3.2f, light);
        line(p, 16.0f, -2.0f, 6.5f, -3.5f, 3.2f, light);
        disc(p, 0.0f, 1.0f, 3.5f, light);
        break;
    case GP100_ICON_EDITING:                            /* a pencil */
        line(p, 14.0f, -14.0f, -7.0f, 7.0f, 10.0f, color);
        line(p, 14.5f, -14.5f, 11.5f, -11.5f, 10.0f, light);
        line(p, -10.0f, 10.0f, -15.0f, 15.0f, 5.0f, light);
        line(p, -15.0f, 15.0f, -17.0f, 17.0f, 2.4f, dark);
        line(p, -8.0f, 20.0f, 18.0f, 20.0f, 2.2f, dark);
        break;
    case GP100_ICON_GUIDE:                              /* an open book */
        box(p, -21.0f, -14.0f, 20.5f, 29.0f, 3.0f, 0.0f, color);
        box(p, 0.5f, -14.0f, 20.5f, 29.0f, 3.0f, 0.0f, color);
        for (int i = 0; i < 4; ++i) {
            const float row = -8.0f + 6.0f * (float)i;
            line(p, -16.0f, row, -6.0f, row, 1.8f, light);
            line(p, 6.0f, row, i == 3 ? 11.0f : 16.0f, row, 1.8f, light);
        }
        break;
    case GP100_ICON_ABOUT:
        disc(p, 0.0f, 0.0f, 20.0f, color);
        disc(p, 0.0f, -9.0f, 2.8f, light);
        line(p, 0.0f, -2.0f, 0.0f, 10.5f, 4.4f, light);
        break;
    case GP100_ICON_CALIBRATE:                          /* a target */
        ring(p, 0.0f, 0.0f, 17.0f, 2.4f, color);
        ring(p, 0.0f, 0.0f, 9.0f, 2.2f, color);
        disc(p, 0.0f, 0.0f, 3.2f, light);
        for (int side = -1; side <= 1; side += 2) {
            line(p, (float)side * 13.0f, 0.0f, (float)side * 21.0f, 0.0f, 2.4f, light);
            line(p, 0.0f, (float)side * 13.0f, 0.0f, (float)side * 21.0f, 2.4f, light);
        }
        break;
    case GP100_ICON_CAR:
        line(p, -8.0f, -8.0f, 6.0f, -8.0f, 7.0f, color);
        line(p, -8.0f, -8.0f, -15.0f, 0.0f, 5.0f, color);
        line(p, 6.0f, -8.0f, 13.0f, 0.0f, 5.0f, color);
        box(p, -21.0f, -3.0f, 42.0f, 12.0f, 4.0f, 0.0f, color);
        line(p, -8.0f, -6.0f, -1.5f, -6.0f, 4.0f, light);
        line(p, 3.0f, -6.0f, 6.0f, -6.0f, 4.0f, light);
        for (int side = -1; side <= 1; side += 2) {
            disc(p, (float)side * 11.5f, 9.0f, 6.0f, behind);
            disc(p, (float)side * 11.5f, 9.0f, 4.6f, light);
        }
        break;
    }
}
