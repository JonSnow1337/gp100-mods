#include "smooth_text.h"

#include <math.h>
#include <string.h>

static uint16_t *pixel(gp100_display_canvas_t *c, int x, int y)
{
    if (x < 0 || y < 0 || x >= c->width || y >= c->height) return NULL;
    size_t sx = (size_t)x, sy = (size_t)y;
    if (c->rotation == GP100_DISPLAY_ROTATION_CLOCKWISE) { sx = (size_t)y; sy = c->storage_height - 1u - (size_t)x; }
    else if (c->rotation == GP100_DISPLAY_ROTATION_COUNTER_CLOCKWISE) { sx = c->storage_width - 1u - (size_t)y; sy = (size_t)x; }
    return &c->pixels[sy * c->stride_pixels + sx];
}

uint16_t gp100_mix(uint16_t from, uint16_t to, unsigned alpha)
{
    const unsigned a = alpha + (alpha >> 7), b = 256u - a;
    const unsigned r = ((from >> 11) * b + (to >> 11) * a + 128u) >> 8;
    const unsigned g = ((from >> 5 & 63u) * b + (to >> 5 & 63u) * a + 128u) >> 8;
    const unsigned l = ((from & 31u) * b + (to & 31u) * a + 128u) >> 8;
    return (uint16_t)(r << 11 | g << 5 | l);
}

uint16_t gp100_get_pixel(gp100_display_canvas_t *c, int x, int y)
{
    const uint16_t *p = pixel(c, x, y);
    return p != NULL ? *p : 0u;
}

void gp100_blend_pixel(gp100_display_canvas_t *c, int x, int y, uint16_t color, unsigned alpha)
{
    uint16_t *p = alpha != 0u ? pixel(c, x, y) : NULL;
    if (p != NULL) *p = gp100_mix(*p, color, alpha > 255u ? 255u : alpha);
}

void gp100_blend_rect(gp100_display_canvas_t *c, int x, int y, int w, int h, uint16_t color, unsigned alpha)
{
    for (int j = y; j < y + h; ++j)
        for (int i = x; i < x + w; ++i) gp100_blend_pixel(c, i, j, color, alpha);
}

static unsigned cover(float distance, unsigned alpha)      /* distance to the edge, negative = inside */
{
    const float part = 0.5f - distance;
    return part <= 0.0f ? 0u : part >= 1.0f ? alpha : (unsigned)(part * (float)alpha);
}

void gp100_round_box(gp100_display_canvas_t *c, float x, float y, float w, float h, float radius, float line,
                     uint16_t color, unsigned alpha)
{
    const float cx = x + w / 2.0f, cy = y + h / 2.0f;
    for (int j = (int)floorf(y); j < (int)ceilf(y + h); ++j) {
        for (int i = (int)floorf(x); i < (int)ceilf(x + w); ++i) {
            const float dx = fabsf((float)i + 0.5f - cx) - w / 2.0f + radius;
            const float dy = fabsf((float)j + 0.5f - cy) - h / 2.0f + radius;
            const float ox = dx > 0.0f ? dx : 0.0f, oy = dy > 0.0f ? dy : 0.0f, in = dx > dy ? dx : dy;
            float d = sqrtf(ox * ox + oy * oy) + (in < 0.0f ? in : 0.0f) - radius;
            if (line > 0.0f && -d - line > d) d = -d - line;
            gp100_blend_pixel(c, i, j, color, cover(d, alpha));
        }
    }
}

void gp100_disc(gp100_display_canvas_t *c, float x, float y, float r, uint16_t color, unsigned alpha)
{
    gp100_round_box(c, x - r, y - r, 2.0f * r, 2.0f * r, r, 0.0f, color, alpha);
}

void gp100_thick_line(gp100_display_canvas_t *c, float x0, float y0, float x1, float y1, float width, uint16_t color, unsigned alpha)
{
    const float half = width / 2.0f, dx = x1 - x0, dy = y1 - y0, length = dx * dx + dy * dy;
    const float left = x0 < x1 ? x0 : x1, right = x0 < x1 ? x1 : x0, top = y0 < y1 ? y0 : y1, bottom = y0 < y1 ? y1 : y0;
    for (int j = (int)floorf(top - half); j <= (int)ceilf(bottom + half); ++j) {
        for (int i = (int)floorf(left - half); i <= (int)ceilf(right + half); ++i) {
            const float px = (float)i + 0.5f - x0, py = (float)j + 0.5f - y0;
            float t = length > 0.0f ? (px * dx + py * dy) / length : 0.0f;
            t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
            const float ox = px - t * dx, oy = py - t * dy;
            gp100_blend_pixel(c, i, j, color, cover(sqrtf(ox * ox + oy * oy) - half, alpha));
        }
    }
}

void gp100_gauge(gp100_display_canvas_t *c, float x, float y, float r, float line, float from, float to, uint16_t color)
{
    const float half = line / 2.0f, mid = r - half;
    for (int j = (int)floorf(y - r - 1.0f); j <= (int)ceilf(y + r + 1.0f); ++j) {
        for (int i = (int)floorf(x - r - 1.0f); i <= (int)ceilf(x + r + 1.0f); ++i) {
            const float dx = (float)i + 0.5f - x, dy = (float)j + 0.5f - y;
            const float d = sqrtf(dx * dx + dy * dy);
            if (fabsf(d - mid) > half + 1.0f) continue;
            float at = (atan2f(dx, -dy) + 2.35619f) / 4.71239f;     /* 0 = lower left, 1 = lower right */
            float end = 0.0f;
            if (at < from || at > to) {                             /* round ends */
                const float a = ((at < from ? from : to) * 4.71239f) - 2.35619f;
                const float ex = dx - mid * sinf(a), ey = dy + mid * cosf(a);
                end = sqrtf(ex * ex + ey * ey) - half;
                /* the open part is nearer to either end */
                const float b = ((at < from ? to : from) * 4.71239f) - 2.35619f;
                const float fx = dx - mid * sinf(b), fy = dy + mid * cosf(b);
                const float other = sqrtf(fx * fx + fy * fy) - half;
                gp100_blend_pixel(c, i, j, color, cover(end < other ? end : other, 255u));
            } else {
                gp100_blend_pixel(c, i, j, color, cover(fabsf(d - mid) - half, 255u));
            }
        }
    }
}

static const gp100_smooth_glyph_t *glyph(const gp100_smooth_font_t *f, char ch)
{
    static const gp100_smooth_glyph_t none = {0u, 0u, 0u, 0u, 0, 0};
    const unsigned char u = (unsigned char)ch;
    if (f->characters != NULL) {
        const char *at = ch != '\0' ? strchr(f->characters, ch) : NULL;
        return at != NULL ? &f->glyphs[at - f->characters] : &none;
    }
    return &f->glyphs[u >= 32u && u < 128u ? u - 32u : '?' - 32u];
}

int gp100_smooth_width(const gp100_smooth_font_t *f, const char *text)
{
    int w = 0;
    for (; *text != '\0'; ++text) w += glyph(f, *text)->advance;
    return w;
}

int gp100_smooth_text(gp100_display_canvas_t *c, const gp100_smooth_font_t *f, int x, int y, const char *text,
                      int max_width, gp100_smooth_align_t align, uint16_t color)
{
    char cut[40];
    size_t n = strlen(text);
    if (n > sizeof(cut) - 2u) n = sizeof(cut) - 2u;
    memcpy(cut, text, n);
    cut[n] = '\0';
    while (n > 1u && gp100_smooth_width(f, cut) > max_width) {
        --n;
        while (n > 1u && cut[n - 1u] == ' ') --n;
        cut[n] = 127;
        cut[n + 1u] = '\0';
    }
    const int width = gp100_smooth_width(f, cut);
    x -= align == SMOOTH_RIGHT ? width : align == SMOOTH_CENTER ? width / 2 : 0;
    for (const char *t = cut; *t != '\0'; ++t) {
        const gp100_smooth_glyph_t *g = glyph(f, *t);
        const uint8_t *row = f->bits + g->offset;
        for (int j = 0; j < g->height; ++j, row += (g->width + 1) / 2)
            for (int i = 0; i < g->width; ++i)
                gp100_blend_pixel(c, x + g->x + i, y + g->y + j, color,
                                  17u * (i & 1 ? row[i / 2] & 15u : row[i / 2] >> 4));
        x += g->advance;
    }
    return width;
}
