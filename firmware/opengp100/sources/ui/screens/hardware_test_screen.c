#include "hardware_test_screen.h"

#include "ui/render/ui_kit.h"
#include "ui/ui_palette.h"

#include <stddef.h>

static bool append_text(char *buffer,
                        size_t capacity,
                        size_t *length,
                        const char *text)
{
    if (buffer == NULL || length == NULL || text == NULL ||
        *length >= capacity) {
        return false;
    }
    while (*text != '\0') {
        if (*length + 1u >= capacity) {
            return false;
        }
        buffer[*length] = *text;
        ++*length;
        ++text;
    }
    buffer[*length] = '\0';
    return true;
}

static bool format_fixed(char *buffer,
                         size_t capacity,
                         int32_t value,
                         uint8_t width)
{
    uint32_t magnitude;
    size_t digits = 1u;
    size_t prefix = 0u;
    size_t index;
    bool negative = value < 0;

    if (buffer == NULL || capacity <= width || width == 0u) {
        return false;
    }
    magnitude = negative ? (uint32_t)(-(value + 1)) + 1u : (uint32_t)value;
    for (uint32_t probe = magnitude; probe >= 10u; probe /= 10u) {
        ++digits;
    }
    if (negative) {
        ++digits;
    }
    if (digits < width) {
        prefix = width - digits;
    }
    for (index = 0u; index < prefix; ++index) {
        buffer[index] = ' ';
    }
    index = width;
    buffer[index] = '\0';
    do {
        buffer[--index] = (char)('0' + magnitude % 10u);
        magnitude /= 10u;
    } while (magnitude != 0u && index != 0u);
    if (negative && index != 0u) {
        buffer[--index] = '-';
    }
    return true;
}

static void draw_pill(const gp100_kit_t *k, int x, int y, int width, const char *text, bool active)
{
    gp100_round_box(k->c, (float)x, (float)y, (float)width, 15.0f, 4.0f, 0.0f, active ? gp100_kit_ink(k, GP100_UI_SUCCESS) : k->panel, 255u);
    (void)gp100_smooth_text(k->c, GP100_KIT_SMALL, x + width / 2, y + 4, text, width - 4, SMOOTH_CENTER, active ? k->bg : k->fg);
}

static void draw_row(const gp100_kit_t *k, int x, int y, const char *label, const char *value)
{
    (void)gp100_smooth_text(k->c, GP100_KIT_SMALL, x, y, label, 60, SMOOTH_LEFT, k->muted);
    (void)gp100_smooth_text(k->c, GP100_KIT_SMALL, x + 42, y, value, 60, SMOOTH_LEFT, k->fg);
}

bool gp100_hardware_test_render(
    gp100_display_canvas_t *canvas,
    const gp100_hardware_test_snapshot_t *snapshot,
    const gp100_hardware_test_theme_t *theme)
{
    char hardware_line[64] = "Board: ";
    char version_line[48] = "Version: ";
    size_t hardware_length = sizeof("Board: ") - 1u;
    size_t version_length = 9u;

    if (canvas == NULL || snapshot == NULL || theme == NULL ||
        snapshot->test == NULL ||
        canvas->width < GP100_UI_LOGICAL_WIDTH ||
        canvas->height < GP100_UI_LOGICAL_HEIGHT) {
        return false;
    }
    if (!append_text(hardware_line, sizeof(hardware_line), &hardware_length,
                     snapshot->hardware_info != NULL
                         ? snapshot->hardware_info
                         : "") ||
        !append_text(version_line, sizeof(version_line), &version_length,
                     snapshot->version != NULL ? snapshot->version : "")) {
        return false;
    }

    const gp100_kit_t k = gp100_kit_begin(canvas);
    char pedal[16], tuner[16], encoder[16];
    if (!format_fixed(tuner, sizeof(tuner), snapshot->tuner_value, 3u) ||
        !format_fixed(pedal, sizeof(pedal), snapshot->pedal_value, 3u) ||
        !format_fixed(encoder, sizeof(encoder), snapshot->encoder_id, 1u)) {
        return false;
    }
    gp100_kit_header(&k, NULL, NULL, false, "HARDWARE TEST", GP100_UI_ACCENT);
    draw_row(&k, 5, 6, "Pedal", pedal);
    draw_row(&k, 5, 19, "Tuner", tuner);
    draw_row(&k, 5, 32, "Encoder", encoder);
    gp100_round_box(canvas, 72.0f, 33.0f, 83.0f, 7.0f, 3.5f, 0.0f, k.faint, 255u);
    if (snapshot->test->encoder_value != 0u)
        gp100_round_box(canvas, 72.0f, 33.0f, 7.0f + 76.0f * (float)snapshot->test->encoder_value / (float)GP100_HARDWARE_TEST_ENCODER_MAX,
                        7.0f, 3.5f, 0.0f, gp100_kit_ink(&k, GP100_UI_SUCCESS), 255u);
    (void)gp100_smooth_text(canvas, GP100_KIT_SMALL, 5, 50, "Key", 40, SMOOTH_LEFT, k.muted);
    draw_pill(&k, 47, 46, 108, gp100_hardware_test_key_label(snapshot->test), snapshot->test->key_pressed);
    draw_pill(&k, 5, 66, 46, snapshot->test->effect_enabled ? "EFFECT" : "BYPASS", false);
    draw_pill(&k, 55, 66, 100, snapshot->test->effect_enabled ? "Hold L+R for BYPASS" : "Hold L+R for EFFECT", false);
    (void)gp100_smooth_text(canvas, GP100_KIT_SMALL, 5, 90, version_line, 150, SMOOTH_LEFT, k.muted);
    (void)gp100_smooth_text(canvas, GP100_KIT_SMALL, 5, 102, hardware_line, 150, SMOOTH_LEFT, k.muted);
    if (snapshot->hardware_variant != NULL)
        (void)gp100_smooth_text(canvas, GP100_KIT_SMALL, 5, 114, snapshot->hardware_variant, 150, SMOOTH_LEFT, k.muted);
    if (snapshot->test->completion_visible) {
        static const char *const lines[] = {"Press any key to exit"};
        gp100_kit_message(&k, 40, 40, GP100_UI_SUCCESS, "Test complete", lines, 1u);
    }
    return true;
}
