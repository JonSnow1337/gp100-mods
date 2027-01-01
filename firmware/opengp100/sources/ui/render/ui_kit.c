#include "ui_kit.h"

#include "ui/ui_geometry.h"
#include "ui/ui_palette.h"

#include <string.h>

enum { kWidth = GP100_UI_LOGICAL_WIDTH, kHeight = GP100_UI_LOGICAL_HEIGHT };
static const int column_x[3] = {27, 80, 133};

gp100_kit_t gp100_kit_over(gp100_display_canvas_t *canvas)
{
    const uint16_t bg = GP100_UI_BACKGROUND;
    const unsigned brightness = (bg >> 11) * 2u + (bg >> 5 & 63u) * 2u + (bg & 31u);     /* 0..219 */
    gp100_kit_t k = {
        .c = canvas, .bg = bg, .fg = GP100_UI_FOREGROUND, .muted = gp100_mix(GP100_UI_MUTED, GP100_UI_FOREGROUND, 120u), .faint = GP100_UI_TRACK,
        .panel = GP100_UI_PANEL, .light = brightness > 110u
    };
    if (!k.light) k.bg = gp100_mix(bg, 0u, 90u);        /* deeper than the panels, so that the light in the middle shows */
    return k;
}

gp100_kit_t gp100_kit_begin(gp100_display_canvas_t *canvas)
{
    const gp100_kit_t k = gp100_kit_over(canvas);
    (void)gp100_display_fill_rect(canvas, 0, 0, kWidth, kHeight, k.bg);
    return k;
}

uint16_t gp100_kit_ink(const gp100_kit_t *k, uint16_t color)
{
    const unsigned brightness = (color >> 11) * 2u + (color >> 5 & 63u) * 2u + (color & 31u);
    return k->light && brightness > 90u ? gp100_mix(color, 0u, 120u) : color;
}

uint16_t gp100_kit_dim(const gp100_kit_t *k, uint16_t color, unsigned amount)
{
    return gp100_mix(color, k->bg, amount);
}

size_t gp100_kit_number(char *out, unsigned value)
{
    char digits[10];
    size_t count = 0u, length = 0u;
    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value != 0u);
    while (count != 0u) out[length++] = digits[--count];
    out[length] = '\0';
    return length;
}

/* The larger font when the whole header fits in it. With a preset (lead) always the small one, so that it is the same for every name. */
static const gp100_smooth_font_t *header_font(const char *lead, const char *text, const char *mode)
{
    const gp100_smooth_font_t *font = GP100_KIT_TEXT;
    if (lead != NULL) return GP100_KIT_SMALL;
    const int width = (text != NULL ? gp100_smooth_width(font, text) + 10 : 0) +
                      (mode != NULL ? gp100_smooth_width(font, mode) + 4 : 0);
    return width <= kWidth - 8 ? font : GP100_KIT_SMALL;
}

void gp100_kit_header(const gp100_kit_t *k, const char *lead, const char *text, bool modified, const char *mode, uint16_t color)
{
    const gp100_smooth_font_t *font = header_font(lead, text, mode);
    const int y = 9 - font->cap_height;
    int x = 4;
    int right = kWidth - 4;
    if (mode != NULL) right -= gp100_smooth_text(k->c, font, right, y, mode, 100, SMOOTH_RIGHT, gp100_kit_ink(k, color));
    if (lead != NULL) x += gp100_smooth_text(k->c, font, x, y, lead, 40, SMOOTH_LEFT, k->muted) + 3;
    if (text != NULL) x += gp100_smooth_text(k->c, font, x, y, text, right - x - 8, SMOOTH_LEFT, k->fg) + 4;
    if (modified) gp100_disc(k->c, (float)x + 1.0f, 6.0f, 2.0f, gp100_kit_ink(k, GP100_UI_ACCENT), 255u);
}

static int tag(const gp100_kit_t *k, int right, int top, const char *text, uint16_t color)
{
    const int width = gp100_smooth_width(GP100_KIT_SMALL, text) + 6;
    gp100_round_box(k->c, (float)(right - width), (float)top, (float)width, 12.0f, 3.0f, 0.0f, gp100_kit_ink(k, color), 255u);
    (void)gp100_smooth_text(k->c, GP100_KIT_SMALL, right - width + 3, top + 2, text, width, SMOOTH_LEFT, k->bg);
    return right - width - 2;
}

void gp100_kit_tags(const gp100_kit_t *k, const char *mode, bool io, unsigned usb_shed, bool narrow)
{
    int right = mode != NULL ? kWidth - 8 - gp100_smooth_width(GP100_KIT_SMALL, mode) : kWidth - 2;
    if (usb_shed != 0u) {
        char text[] = "USB -0";
        text[5] = (char)('0' + (usb_shed > 9u ? 9u : usb_shed));
        right = tag(k, right, 1, text, GP100_UI_DANGER);
        if (narrow && io) {             /* left of where the drum bars are */
            (void)tag(k, 137, 14, "I/O", GP100_UI_ACCENT);
            return;
        }
    }
    if (io) (void)tag(k, right, 1, "I/O", GP100_UI_ACCENT);
}

void gp100_kit_glow(const gp100_kit_t *k, int cx, int cy, int radius_x, int radius_y, uint16_t color, unsigned strength)
{
    /* RGB565 has few steps: an ordered pattern hides the edges between them. */
    static const uint8_t order[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    const int r = (color >> 11) - (k->bg >> 11), g = (color >> 5 & 63) - (k->bg >> 5 & 63), b = (color & 31) - (k->bg & 31);
    const int scale_x = 65536 / (radius_x * radius_x), scale_y = 65536 / (radius_y * radius_y);
    const int top = cy - radius_y < 0 ? 0 : cy - radius_y;
    const int bottom = cy + radius_y >= kHeight ? kHeight - 1 : cy + radius_y;
    for (int y = top; y <= bottom; ++y) {
        const int row = (y - cy) * (y - cy) * scale_y;
        for (int x = cx - radius_x < 0 ? 0 : cx - radius_x; x <= cx + radius_x && x < kWidth; ++x) {
            const int left = 65536 - row - (x - cx) * (x - cx) * scale_x;
            if (left <= 0) continue;
            int part = (left >> 8) * (int)strength;                 /* 0..65280 */
            if (y < 20) part = part * (y + 4) / 24;                 /* the header stays calm */
            const int add = order[y & 3][x & 3] * 4096 + 2048;
            const int nr = (k->bg >> 11) + ((r * part + add) >> 16);
            const int ng = (k->bg >> 5 & 63) + ((g * part + add) >> 16);
            const int nb = (k->bg & 31) + ((b * part + add) >> 16);
            (void)gp100_display_put_pixel(k->c, x, y, (uint16_t)(nr << 11 | ng << 5 | nb));
        }
    }
}

void gp100_kit_ticks(const gp100_kit_t *k, int y, const uint16_t *colors, const uint8_t *alpha, size_t count, size_t at)
{
    if (count == 0u) return;
    const int n = (int)count;
    const int pitch = n * 7 <= 150 ? 7 : 150 / n;
    for (int i = 0; i < n; ++i) {
        const bool here = (size_t)i == at;
        gp100_blend_rect(k->c, 80 - n * pitch / 2 + i * pitch, here ? y - 1 : y, pitch - 2, here ? 4 : 2,
                         here ? k->fg : gp100_kit_ink(k, colors[i]), here || alpha == NULL ? 255u : alpha[i]);
    }
}

int gp100_kit_text(const gp100_kit_t *k, const gp100_smooth_font_t *font, int x, int y, const char *text, int width,
                   gp100_smooth_align_t align, uint16_t color)
{
    if (font != GP100_KIT_SMALL && gp100_smooth_width(font, text) > width) {
        const gp100_smooth_font_t *less = font == GP100_KIT_BIG ? GP100_KIT_MEDIUM : font == GP100_KIT_MEDIUM ? GP100_KIT_VALUE
            : font == GP100_KIT_VALUE ? GP100_KIT_TEXT : GP100_KIT_SMALL;
        return gp100_kit_text(k, less, x, y + (font->cap_height - less->cap_height + 1) / 2, text, width, align, color);
    }
    return gp100_smooth_text(k->c, font, x, y, text, width, align, color);
}

void gp100_kit_name(const gp100_kit_t *k, const char *text, uint16_t color)
{
    (void)gp100_kit_text(k, GP100_KIT_MEDIUM, 80, 49, text, 156, SMOOTH_CENTER, color);
}

void gp100_kit_pages(const gp100_kit_t *k, int y, size_t page, size_t count, uint16_t color)
{
    int right = 156;
    for (size_t i = count; count > 1u && i-- > 0u; right -= 7)
        gp100_disc(k->c, (float)right - 2.5f, (float)y, i == page ? 2.5f : 1.5f, i == page ? gp100_kit_ink(k, color) : k->muted, 255u);
}

static void chevrons(const gp100_kit_t *k, int cx, int y, int half, uint16_t color)
{
    const float left = (float)(cx - half), right = (float)(cx + half), at = (float)y + 0.5f;
    gp100_thick_line(k->c, left + 3.0f, at - 3.0f, left, at, 1.4f, color, 255u);
    gp100_thick_line(k->c, left, at, left + 3.0f, at + 3.0f, 1.4f, color, 255u);
    gp100_thick_line(k->c, right - 3.0f, at - 3.0f, right, at, 1.4f, color, 255u);
    gp100_thick_line(k->c, right, at, right - 3.0f, at + 3.0f, 1.4f, color, 255u);
}

/* A number inside the ring and its unit below; false = too long for that. */
static bool ring_value(const gp100_kit_t *k, int cx, int cy, int radius, const char *value, bool draw)
{
    char number[8];
    size_t n = 0u;
    while (n < sizeof(number) - 1u && value[n] != '\0' && strchr("+-.0123456789", value[n]) != NULL) {
        number[n] = value[n];
        ++n;
    }
    number[n] = '\0';
    const int room = 2 * radius - 5;
    const gp100_smooth_font_t *font = GP100_KIT_VALUE;
    if (gp100_smooth_width(font, number) > room - 3) font = GP100_KIT_SMALL;
    if (n == 0u || gp100_smooth_width(font, number) > room + 1 || gp100_smooth_width(GP100_KIT_SMALL, value + n) > 17) return false;
    if (!draw) return true;
    const bool unit = value[n] != '\0';
    (void)gp100_smooth_text(k->c, font, cx, cy + (unit ? 3 : 4) - font->cap_height, number, 24, SMOOTH_CENTER, k->fg);
    if (unit) (void)gp100_smooth_text(k->c, GP100_KIT_SMALL, cx, cy + radius + 1 - GP100_KIT_SMALL->cap_height, value + n, 20, SMOOTH_CENTER, k->muted);
    return true;
}

void gp100_kit_knobs(const gp100_kit_t *k, const gp100_kit_knob_t knobs[3], uint16_t accent, int y, int radius, int label_y)
{
    /* One size for the three labels. */
    const gp100_smooth_font_t *label = GP100_KIT_TEXT;
    for (int i = 0; i < 3; ++i)
        if (knobs[i].kind != GP100_KIT_NONE && gp100_smooth_width(GP100_KIT_TEXT, knobs[i].label) > 53) label = GP100_KIT_SMALL;
    for (int i = 0; i < 3; ++i) {
        const gp100_kit_knob_t *knob = &knobs[i];
        const uint16_t color = gp100_kit_ink(k, knob->color != 0u ? knob->color : accent);
        const int cx = column_x[i];
        if (knob->kind == GP100_KIT_NONE) continue;
        const bool alone = (i == 0 || knobs[i - 1].kind == GP100_KIT_NONE) && (i == 2 || knobs[i + 1].kind == GP100_KIT_NONE);
        const gp100_smooth_font_t *font = gp100_smooth_width(GP100_KIT_TEXT, knob->value) <= 51 || alone ? GP100_KIT_TEXT : GP100_KIT_SMALL;
        /* Smaller when that leaves room for the arrows. */
        if (knob->kind == GP100_KIT_CHOICE && !alone && gp100_smooth_width(font, knob->value) > 39 &&
            gp100_smooth_width(GP100_KIT_SMALL, knob->value) <= 39) font = GP100_KIT_SMALL;
        const int width = gp100_smooth_width(font, knob->value);
        if (knob->kind == GP100_KIT_DIAL) {
            const float ratio = knob->ratio < 0.0f ? 0.0f : knob->ratio > 1.0f ? 1.0f : knob->ratio;
            const bool inside = ring_value(k, cx, y, radius, knob->value, false);
            const float from = inside ? 0.0f : 1.0f / 6.0f, span = inside ? 1.0f : 2.0f / 3.0f;
            gp100_gauge(k->c, (float)cx, (float)y, (float)radius, 3.0f, from, from + span, k->faint);
            if (ratio > 0.004f) gp100_gauge(k->c, (float)cx, (float)y, (float)radius, 3.0f, from, from + span * ratio, color);
            if (inside) (void)ring_value(k, cx, y, radius, knob->value, true);
            else (void)gp100_smooth_text(k->c, font, cx, y + 5, knob->value, 52, SMOOTH_CENTER, k->fg);
        } else if (knob->kind == GP100_KIT_SWITCH) {
            const bool on = knob->ratio > 0.0f;
            gp100_round_box(k->c, (float)cx - 13.0f, (float)y - 7.0f, 26.0f, 14.0f, 7.0f, 0.0f, on ? color : k->faint, 255u);
            gp100_disc(k->c, on ? (float)cx + 6.0f : (float)cx - 6.0f, (float)y, 5.0f, on ? k->bg : k->muted, 255u);
        } else {
            int text_x = cx, half = width / 2 + 7;
            if (alone && text_x - half < 2) text_x = 2 + half;
            if (alone && text_x + half > kWidth - 2) text_x = kWidth - 2 - half;
            (void)gp100_smooth_text(k->c, font, text_x, y - 4, knob->value, alone ? 130 : 52, SMOOTH_CENTER, k->fg);
            if (half < 18) half = 18;
            if (alone || half <= 26) chevrons(k, text_x, y, half, color);
        }
        (void)gp100_smooth_text(k->c, label, cx, label_y, knob->label, alone ? 100 : 53,
                                SMOOTH_CENTER, gp100_mix(k->muted, k->fg, 110u));
    }
}

typedef struct hint_part {
    char key[12], word[28];
} hint_part_t;

/* "[KEY] word [KEY] word": the last part takes the rest. */
static int split_hint(const char *p, hint_part_t parts[3])
{
    int count = 0;
    while (*p != '\0' && count < 3) {
        hint_part_t *part = &parts[count];
        size_t key = 0u, word = 0u;
        while (*p == ' ') ++p;
        if (*p == '\0') break;
        if (*p == '[') {
            for (++p; *p != '\0' && *p != ']'; ++p)
                if (key + 1u < sizeof(part->key)) part->key[key++] = *p;
            if (*p == ']') ++p;
            while (*p == ' ') ++p;
        }
        for (; *p != '\0' && *p != '['; ++p)
            if (word + 1u < sizeof(part->word)) part->word[word++] = *p;
        while (word != 0u && part->word[word - 1u] == ' ') --word;
        part->key[key] = '\0';
        part->word[word] = '\0';
        ++count;
    }
    return count;
}

static int part_width(const hint_part_t *part, const gp100_smooth_font_t *font)
{
    return (part->key[0] != '\0' ? gp100_smooth_width(GP100_KIT_SMALL, part->key) + 7 : 0) +
           (part->key[0] != '\0' && part->word[0] != '\0' ? 4 : 0) + gp100_smooth_width(font, part->word) - (part->word[0] != '\0');
}

static void draw_part(const gp100_kit_t *k, int x, const hint_part_t *part, const gp100_smooth_font_t *font)
{
    if (part->key[0] != '\0') {
        const int cap = gp100_smooth_width(GP100_KIT_SMALL, part->key) + 7;
        gp100_round_box(k->c, (float)x, 115.0f, (float)cap, 12.0f, 3.0f, 0.0f, k->faint, 255u);
        (void)gp100_smooth_text(k->c, GP100_KIT_SMALL, x + 4, 124 - GP100_KIT_SMALL->cap_height, part->key, cap, SMOOTH_LEFT, k->fg);
        x += cap + 4;
    }
    (void)gp100_smooth_text(k->c, font, x, 124 - font->cap_height, part->word, kWidth + 1 - x, SMOOTH_LEFT, k->muted);
}

void gp100_kit_hint_pages(const gp100_kit_t *k, const char *markup, size_t page, size_t count, uint16_t color)
{
    enum { kLeft = 3, kRight = 157 };
    hint_part_t parts[3];
    if (markup == NULL) return;
    const int shown = split_hint(markup, parts);
    if (shown == 0) return;
    /* One size for the words of the line. */
    const gp100_smooth_font_t *font = GP100_KIT_TEXT;
    int total = 0;
    for (int i = 0; i < shown; ++i) total += part_width(&parts[i], font) + 6;
    if (total - 6 + (count > 1u ? (int)count * 5 + 2 : 0) > kRight - kLeft) font = GP100_KIT_SMALL;
    if (shown == 1 && strcmp(parts[0].key, "EXIT") == 0) {          /* EXIT always stands right */
        draw_part(k, kRight - part_width(&parts[0], font), &parts[0], font);
        return;
    }
    draw_part(k, kLeft, &parts[0], font);
    int from = kLeft + part_width(&parts[0], font), to = kRight;
    if (shown > 1) {
        to = kRight - part_width(&parts[shown - 1], font);
        draw_part(k, to, &parts[shown - 1], font);
    }
    if (shown > 2) draw_part(k, (from + to - part_width(&parts[1], font)) / 2, &parts[1], font);
    if (count < 2u) return;
    const int fits = (to - from) / (int)(count + 1u), pitch = fits > 8 ? 8 : fits;
    for (size_t i = 0u; i < count; ++i)
        gp100_disc(k->c, (float)(from + to) / 2.0f + ((float)i - (float)(count - 1u) / 2.0f) * (float)pitch, 121.0f,
                   i == page ? 2.5f : 1.5f, i == page ? gp100_kit_ink(k, color) : k->muted, 255u);
}

void gp100_kit_hint(const gp100_kit_t *k, const char *markup)
{
    gp100_kit_hint_pages(k, markup, 0u, 0u, 0u);
}

void gp100_kit_warning(const gp100_kit_t *k, const char *text)
{
    gp100_round_box(k->c, 2.0f, 115.0f, 156.0f, 13.0f, 3.0f, 0.0f, gp100_kit_ink(k, GP100_UI_SELECTION), 255u);
    (void)gp100_kit_text(k, GP100_KIT_TEXT, 80, 118, text, 152, SMOOTH_CENTER, k->bg);
}

/* Darken what is around a sheet; under it nothing is seen anyway. */
static void sheet(const gp100_kit_t *k, int from, int to, int x, int y, int width, int height)
{
    gp100_blend_rect(k->c, 0, from, kWidth, y + 4 - from, k->bg, 170u);
    gp100_blend_rect(k->c, 0, y + height - 4, kWidth, to - (y + height - 4), k->bg, 170u);
    gp100_blend_rect(k->c, 0, y + 4, x + 1, height - 8, k->bg, 170u);
    gp100_blend_rect(k->c, x + width - 1, y + 4, kWidth - (x + width - 1), height - 8, k->bg, 170u);
    gp100_round_box(k->c, (float)x, (float)y, (float)width, (float)height, 5.0f, 0.0f, k->panel, 255u);
}

void gp100_kit_list(const gp100_kit_t *k, const gp100_kit_list_t *list)
{
    const int title = list->title != NULL ? 13 : 0, help = list->help != NULL ? 12 : 0;
    const int room = 95 - title - help;
    const int step = (int)list->count * 14 > room ? room / (int)list->count : 14;
    const int height = 5 + title + (int)list->count * step + help;
    const int top = 113 - height;
    /* One font for all entries: the larger one when every row has room for it. */
    const gp100_smooth_font_t *font = GP100_KIT_TEXT;
    for (size_t i = 0u; i < list->count; ++i) {
        const char *value = list->values != NULL ? list->values[i] : NULL;
        if (gp100_smooth_width(font, list->names[i]) + (value != NULL ? gp100_smooth_width(font, value) + 6 : 0) > 136) font = GP100_KIT_SMALL;
    }
    const uint16_t accent = gp100_kit_ink(k, list->accent);
    sheet(k, 14, kHeight, 5, top, 150, height);
    gp100_blend_rect(k->c, 0, 113, kWidth, kHeight - 113, k->bg, 255u);
    if (list->title != NULL) (void)gp100_kit_text(k, GP100_KIT_TEXT, 12, top + 4, list->title, 136, SMOOTH_LEFT, accent);
    for (size_t i = 0u; i < list->count; ++i) {
        const bool here = i == list->selected;
        const int y = top + 3 + title + (int)i * step, text_y = y + (step - font->cap_height) / 2;
        if (here) gp100_round_box(k->c, 8.0f, (float)y, 144.0f, (float)step, 4.0f, 0.0f, accent, 255u);
        int used = gp100_smooth_text(k->c, font, 12, text_y, list->names[i], 136, SMOOTH_LEFT, here ? k->bg : k->fg);
        if (list->values != NULL && list->values[i] != NULL) {
            uint16_t color = here ? k->bg : k->muted;
            if ((list->idle >> i & 1u) != 0u) color = gp100_mix(color, here ? accent : k->panel, 110u);
            (void)gp100_smooth_text(k->c, font, 148, text_y, list->values[i], 132 - used, SMOOTH_RIGHT, color);
        }
    }
    if (list->help != NULL)
        (void)gp100_smooth_text(k->c, GP100_KIT_SMALL, 80, top + height - 11, list->help, 142, SMOOTH_CENTER, k->muted);
}

void gp100_kit_message(const gp100_kit_t *k, int y, int height, uint16_t color, const char *title,
                       const char *const *lines, size_t count)
{
    sheet(k, 14, y + height > 86 ? kHeight : 84, 6, y, 148, height);
    gp100_round_box(k->c, 6.0f, (float)y, 148.0f, (float)height, 5.0f, 1.5f, gp100_kit_ink(k, color), 255u);
    (void)gp100_kit_text(k, GP100_KIT_MEDIUM, 80, y + 7, title, 138, SMOOTH_CENTER, gp100_kit_ink(k, color));
    const gp100_smooth_font_t *font = GP100_KIT_TEXT;       /* the same for all lines */
    for (size_t i = 0u; i < count; ++i)
        if (lines[i] != NULL && gp100_smooth_width(font, lines[i]) > 142) font = GP100_KIT_SMALL;
    for (size_t i = 0u; i < count; ++i)
        if (lines[i] != NULL)
            (void)gp100_smooth_text(k->c, font, 80, y + 22 + (int)i * 12, lines[i], 142, SMOOTH_CENTER, i == 0u ? k->fg : k->muted);
}

void gp100_kit_button(const gp100_kit_t *k, int cx, int y, int width, const char *text, uint16_t color, bool selected)
{
    gp100_round_box(k->c, (float)cx - (float)width / 2.0f, (float)y, (float)width, 18.0f, 5.0f, 0.0f,
                    selected ? gp100_kit_ink(k, color) : k->panel, 255u);
    (void)gp100_kit_text(k, GP100_KIT_VALUE, cx, y + 5, text, width - 6, SMOOTH_CENTER, selected ? k->bg : k->fg);
}

void gp100_kit_minus(const gp100_kit_t *k, int cx, int cy, int arm, uint16_t color)
{
    gp100_blend_rect(k->c, cx - arm, cy - 1, 2 * arm, 2, color, 255u);
}

void gp100_kit_plus(const gp100_kit_t *k, int cx, int cy, int arm, uint16_t color)
{
    gp100_kit_minus(k, cx, cy, arm, color);
    gp100_blend_rect(k->c, cx - 1, cy - arm, 2, 2 * arm, color, 255u);
}

void gp100_kit_footswitch(const gp100_kit_t *k, int cx, int cy, bool plus, uint16_t color)
{
    gp100_round_box(k->c, (float)cx - 7.0f, (float)cy - 7.0f, 14.0f, 14.0f, 7.0f, 1.3f, color, 255u);
    if (plus) gp100_kit_plus(k, cx, cy, 3, color);
    else gp100_kit_minus(k, cx, cy, 3, color);
}

void gp100_kit_padlock(const gp100_kit_t *k, int cx, int cy, int scale, uint16_t color, bool open)
{
    const float s = (float)scale, x = (float)cx, y = (float)cy;
    const float line = 1.5f * s, leg = 2.6f * s, bow = y - 2.5f * s - (open ? 2.0f * s : 0.0f);
    gp100_gauge(k->c, x, bow, leg + line / 2.0f, line, 1.0f / 6.0f, 5.0f / 6.0f, color);
    gp100_thick_line(k->c, x - leg, bow, x - leg, y, line, color, 255u);
    gp100_thick_line(k->c, x + leg, bow, x + leg, open ? bow + 0.6f * s : y, line, color, 255u);
    gp100_round_box(k->c, x - 4.5f * s, y - 0.5f * s, 9.0f * s, 6.5f * s, 1.3f * s, 0.0f, color, 255u);
    if (scale > 1) gp100_round_box(k->c, x - 0.6f * s, y + 1.2f * s, 1.2f * s, 3.0f * s, 0.5f * s, 0.0f, k->bg, 255u);
}

void gp100_kit_knob_mark(const gp100_kit_t *k, int x, int y, size_t knob, uint16_t color)
{
    for (size_t i = 0u; i < 3u; ++i)
        gp100_round_box(k->c, (float)x + 7.0f * (float)i, (float)y, 5.0f, 5.0f, 2.5f, i == knob ? 0.0f : 1.0f,
                        i == knob ? gp100_kit_ink(k, color) : k->muted, 255u);
}
