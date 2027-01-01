#ifndef GP100_UI_KIT_H
#define GP100_UI_KIT_H
/*
 * The parts every screen is made of: a header line, one lit thing in the middle (the "hero") with its neighbours dimmed
 * beside it, a dial or switch above each Quick knob, and a line of button hints. The colors come from the theme.
 *
 *   y   3..9    header or ticks             y  67..105  what the three Quick knobs do
 *   y  10..45   hero                        y 115..126  button hints
 *   y  49..60   its name
 */
#include "smooth_text.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* One family, hard edges at every size. VALUE is the one for the names of effects: the longest still fits. */
#define GP100_KIT_SMALL (&gp100_smooth_small)
#define GP100_KIT_TEXT (&gp100_smooth_text_font)
#define GP100_KIT_VALUE (&gp100_smooth_value)
#define GP100_KIT_MEDIUM (&gp100_smooth_medium)
#define GP100_KIT_BIG (&gp100_smooth_big)
#define GP100_KIT_HUGE (&gp100_smooth_huge)

typedef struct gp100_kit {
    gp100_display_canvas_t *c;
    uint16_t bg, fg, muted, faint, panel;
    bool light;                 /* a theme with dark text on a light screen */
} gp100_kit_t;

typedef enum gp100_kit_knob_kind {
    GP100_KIT_NONE,             /* the knob does nothing here */
    GP100_KIT_DIAL,             /* a value from 0 to 1 in `ratio` */
    GP100_KIT_SWITCH,           /* ratio 0 = off, else on */
    GP100_KIT_CHOICE            /* one of several words */
} gp100_kit_knob_kind_t;

typedef struct gp100_kit_knob {
    gp100_kit_knob_kind_t kind;
    const char *label;
    const char *value;
    float ratio;
    uint16_t color;             /* 0 = the accent of the row */
} gp100_kit_knob_t;

typedef struct gp100_kit_list {
    const char *title;          /* NULL = none */
    const char *const *names;
    const char *const *values;  /* NULL = a plain menu */
    size_t count;
    size_t selected;
    const char *help;           /* a line below the entries, NULL = none */
    uint16_t accent;
    unsigned idle;              /* bit n: the value of row n has no effect now */
} gp100_kit_list_t;

/* The colors of the theme; also fills the screen. */
gp100_kit_t gp100_kit_begin(gp100_display_canvas_t *canvas);
/* The same without filling the screen, to draw over a finished picture. */
gp100_kit_t gp100_kit_over(gp100_display_canvas_t *canvas);
/* A color that can be read on the background, also in a light theme. */
uint16_t gp100_kit_ink(const gp100_kit_t *k, uint16_t color);
uint16_t gp100_kit_dim(const gp100_kit_t *k, uint16_t color, unsigned amount);     /* 0 = as it is, 255 = gone */

/* "P01 NAME *            EDIT": lead is muted, both can be NULL. */
void gp100_kit_header(const gp100_kit_t *k, const char *lead, const char *text, bool modified, const char *mode, uint16_t color);
/* Small filled tags left of the mode name: I/O settings changed, effects off because of USB audio.
 * narrow: with both, "I/O" goes below (the large number of Play is beside them). */
void gp100_kit_tags(const gp100_kit_t *k, const char *mode, bool io, unsigned usb_shed, bool narrow);
void gp100_kit_glow(const gp100_kit_t *k, int cx, int cy, int radius_x, int radius_y, uint16_t color, unsigned strength);
/* One tick per place, the current one high and bright (at = count: none). alpha per place, NULL = all full. */
void gp100_kit_ticks(const gp100_kit_t *k, int y, const uint16_t *colors, const uint8_t *alpha, size_t count, size_t at);
/* In `font` when it fits, else the next smaller one that does, else cut. Returns the width.
 * Only for fixed words: names you scroll through (presets, effects) use gp100_smooth_text, or the font changes from one to the next. */
int gp100_kit_text(const gp100_kit_t *k, const gp100_smooth_font_t *font, int x, int y, const char *text, int width,
                   gp100_smooth_align_t align, uint16_t color);
void gp100_kit_name(const gp100_kit_t *k, const char *text, uint16_t color);        /* the hero's name, at y 49 */
void gp100_kit_pages(const gp100_kit_t *k, int y, size_t page, size_t count, uint16_t color);       /* dots at the right edge */
/* The three Quick knobs: the number in a ring and its unit in the gap of the ring. `y` is the middle, the labels begin at `label_y`. */
void gp100_kit_knobs(const gp100_kit_t *k, const gp100_kit_knob_t knobs[3], uint16_t accent, int y, int radius, int label_y);
#define GP100_KIT_KNOBS 81, 14, 99          /* with a button line below */
#define GP100_KIT_KNOBS_LOW 99, 15, 116     /* without one */
/* "[PARA] keep  [EXIT] cancel": words in brackets are buttons. The first stands left, the last right. */
void gp100_kit_hint(const gp100_kit_t *k, const char *markup);
/* The same with a dot per page between them. */
void gp100_kit_hint_pages(const gp100_kit_t *k, const char *markup, size_t page, size_t count, uint16_t color);
void gp100_kit_warning(const gp100_kit_t *k, const char *text);                     /* instead of the hint */
/* A menu on a sheet over the darkened screen. With values: "name ... value". */
void gp100_kit_list(const gp100_kit_t *k, const gp100_kit_list_t *list);
/* A short message on a sheet, up to four lines (NULL = no line); only the part of the screen it needs gets darker. */
void gp100_kit_message(const gp100_kit_t *k, int y, int height, uint16_t color, const char *title,
                       const char *const *lines, size_t count);
void gp100_kit_button(const gp100_kit_t *k, int cx, int y, int width, const char *text, uint16_t color, bool selected);
void gp100_kit_plus(const gp100_kit_t *k, int cx, int cy, int arm, uint16_t color);
void gp100_kit_minus(const gp100_kit_t *k, int cx, int cy, int arm, uint16_t color);
/* A footswitch: a ring with - or + in it. */
void gp100_kit_footswitch(const gp100_kit_t *k, int cx, int cy, bool plus, uint16_t color);
void gp100_kit_padlock(const gp100_kit_t *k, int cx, int cy, int scale, uint16_t color, bool open);
/* Which of the three Quick knobs: three small circles, one filled. 19 x 5 pixels. */
void gp100_kit_knob_mark(const gp100_kit_t *k, int x, int y, size_t knob, uint16_t color);
size_t gp100_kit_number(char *out, unsigned value);      /* no printf; returns the length */

#endif
