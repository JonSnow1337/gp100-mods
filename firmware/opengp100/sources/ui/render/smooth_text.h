#ifndef GP100_SMOOTH_TEXT_H
#define GP100_SMOOTH_TEXT_H
/* Antialiased drawing: blended pixels, rounded boxes, lines, dials and proportional fonts. */
#include "display_canvas.h"

typedef struct { uint16_t offset; uint8_t width, height, advance; int8_t x, y; } gp100_smooth_glyph_t;
/* characters: which ones the font has, NULL = 32..127 (127 is the ellipsis) */
typedef struct { const uint8_t *bits; const gp100_smooth_glyph_t *glyphs; const char *characters; uint8_t cap_height; } gp100_smooth_font_t;
extern const gp100_smooth_font_t gp100_smooth_small, gp100_smooth_text_font, gp100_smooth_value, gp100_smooth_medium, gp100_smooth_big, gp100_smooth_huge;

typedef enum { SMOOTH_LEFT, SMOOTH_CENTER, SMOOTH_RIGHT } gp100_smooth_align_t;

uint16_t gp100_mix(uint16_t from, uint16_t to, unsigned alpha);                      /* alpha 0..255 */
uint16_t gp100_get_pixel(gp100_display_canvas_t *c, int x, int y);
void gp100_blend_pixel(gp100_display_canvas_t *c, int x, int y, uint16_t color, unsigned alpha);
void gp100_blend_rect(gp100_display_canvas_t *c, int x, int y, int w, int h, uint16_t color, unsigned alpha);
/* line = 0 fills the box, else it is the width of the outline. */
void gp100_round_box(gp100_display_canvas_t *c, float x, float y, float w, float h, float radius, float line,
                     uint16_t color, unsigned alpha);
void gp100_disc(gp100_display_canvas_t *c, float x, float y, float radius, uint16_t color, unsigned alpha);
void gp100_thick_line(gp100_display_canvas_t *c, float x0, float y0, float x1, float y1, float width, uint16_t color, unsigned alpha);
/* A gauge ring open at the bottom (270 degrees), drawn from `from` to `to` (0..1). */
void gp100_gauge(gp100_display_canvas_t *c, float x, float y, float radius, float line, float from, float to, uint16_t color);
int gp100_smooth_width(const gp100_smooth_font_t *f, const char *text);
/* y is the top of the capitals. Cut with an ellipsis when wider than max_width. Returns the drawn width. */
int gp100_smooth_text(gp100_display_canvas_t *c, const gp100_smooth_font_t *f, int x, int y, const char *text,
                      int max_width, gp100_smooth_align_t align, uint16_t color);
#endif
