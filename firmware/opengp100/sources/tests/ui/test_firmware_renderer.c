#include "assets/ui/development_font.h"
#include "ui/firmware_renderer.h"

#include <string.h>

static uint16_t loaded_positions[5];
static size_t loaded_count;

static void test_preset_name_loader(uint16_t position,
                                   char name[GP100_PRESET_NAME_SIZE + 1u])
{
    if (loaded_count < sizeof(loaded_positions) / sizeof(loaded_positions[0])) {
        loaded_positions[loaded_count] = position;
    }
    ++loaded_count;
    memcpy(name, "Preset", sizeof("Preset"));
}

static bool render_mode(gp100_firmware_renderer_t *renderer,
                        gp100_display_canvas_t *canvas,
                        gp100_firmware_runtime_t *runtime,
                        gp100_ui_mode_t mode,
                        const gp100_firmware_render_context_t *context)
{
    memset(canvas->pixels, 0xa5,
           canvas->stride_pixels * canvas->storage_height *
               sizeof(uint16_t));
    return gp100_ui_runtime_set_mode(
               &runtime->ui, mode, &runtime->preset,
               &runtime->settings) &&
           gp100_firmware_renderer_render(
               renderer, canvas, runtime, context);
}

/* The picture of Play or Edit with this gain, these outputs and this cabinet setting. */
static bool picture(gp100_firmware_renderer_t *renderer, gp100_display_canvas_t *canvas,
                    gp100_firmware_runtime_t *runtime, gp100_ui_mode_t mode,
                    const gp100_firmware_render_context_t *context,
                    int16_t gain, int16_t output, int16_t no_cab, uint16_t *out)
{
    gp100_settings_record_t *s = &runtime->settings;
    if (!gp100_settings_set_i16(s, GP100_SETTINGS_INPUT_LEVEL_DB, gain) ||
        !gp100_settings_set_i16(s, GP100_SETTINGS_OUTPUT_LEFT, output) ||
        !gp100_settings_set_i16(s, GP100_SETTINGS_OUTPUT_RIGHT, output) ||
        !gp100_settings_set_i16(s, GP100_SETTINGS_NO_CAB_LEFT, no_cab) ||
        !gp100_settings_set_i16(s, GP100_SETTINGS_NO_CAB_RIGHT, no_cab) ||
        !render_mode(renderer, canvas, runtime, mode, context)) {
        return false;
    }
    memcpy(out, canvas->pixels, GP100_UI_LOGICAL_WIDTH * GP100_UI_LOGICAL_HEIGHT * sizeof(uint16_t));
    return true;
}

/* The input gain is no warning; changed outputs and a cabinet that is off are, with a gain set or not. */
static bool test_io_warning(gp100_firmware_renderer_t *renderer, gp100_display_canvas_t *canvas,
                            gp100_firmware_runtime_t *runtime, const gp100_firmware_render_context_t *context)
{
    static uint16_t plain[GP100_UI_LOGICAL_WIDTH * GP100_UI_LOGICAL_HEIGHT], other[GP100_UI_LOGICAL_WIDTH * GP100_UI_LOGICAL_HEIGHT],
                    with_gain[GP100_UI_LOGICAL_WIDTH * GP100_UI_LOGICAL_HEIGHT];
    const gp100_ui_mode_t modes[] = {GP100_UI_MODE_PLAY, GP100_UI_MODE_EDIT};
    const struct { int16_t output, no_cab; } warned[] = {
        {GP100_OUTPUT_CHAIN_AND_DRUMS, 1}, {GP100_OUTPUT_DRUMS, 0}, {GP100_OUTPUT_CHAIN, 0}
    };
    for (size_t m = 0u; m < 2u; ++m) {
        if (!picture(renderer, canvas, runtime, modes[m], context, 0, GP100_OUTPUT_CHAIN_AND_DRUMS, 0, plain)) return false;
        for (int16_t gain = -6; gain <= 6; gain += 12) {
            if (!picture(renderer, canvas, runtime, modes[m], context, gain, GP100_OUTPUT_CHAIN_AND_DRUMS, 0, other) ||
                memcmp(plain, other, sizeof(plain)) != 0) {
                return false;
            }
        }
        for (size_t i = 0u; i < sizeof(warned) / sizeof(warned[0]); ++i) {
            if (!picture(renderer, canvas, runtime, modes[m], context, 0, warned[i].output, warned[i].no_cab, other) ||
                !picture(renderer, canvas, runtime, modes[m], context, 6, warned[i].output, warned[i].no_cab, with_gain) ||
                memcmp(plain, other, sizeof(plain)) == 0 || memcmp(other, with_gain, sizeof(other)) != 0) {
                return false;
            }
        }
    }
    return true;
}

int main(void)
{
    uint16_t pixels[GP100_UI_LOGICAL_WIDTH *
                    GP100_UI_LOGICAL_HEIGHT];
    int32_t looper_storage[512];
    gp100_preset_record_t preset;
    gp100_settings_record_t settings;
    gp100_firmware_runtime_t runtime;
    gp100_firmware_renderer_t renderer;
    gp100_display_canvas_t canvas;
    gp100_firmware_render_context_t context = {
        "development",
        "Destination",
        "GP-100",
        "reference board",
        440,
        2048,
        0u,
        NULL,
    };
    const gp100_bitmap_font_t *font =
        gp100_development_font_5x7();
    gp100_ui_mode_t mode;

    if (!gp100_make_development_preset(&preset, "Development") ||
        !gp100_make_development_settings(&settings) ||
        !gp100_firmware_runtime_init(
            &runtime, 0u, &preset, &settings,
            looper_storage,
            sizeof(looper_storage) / sizeof(looper_storage[0]),
            0u, 4095u) ||
        !gp100_firmware_renderer_init_with_fonts(
            &renderer, gp100_development_font_10x14(), font, font) ||
        !gp100_display_canvas_init(
            &canvas, pixels, GP100_UI_LOGICAL_WIDTH,
            GP100_UI_LOGICAL_HEIGHT,
            GP100_UI_LOGICAL_WIDTH)) {
        return 1;
    }
    for (mode = GP100_UI_MODE_PLAY;
         mode <= GP100_UI_MODE_HARDWARE_TEST;
         mode = (gp100_ui_mode_t)(mode + 1)) {
        if (!render_mode(
                &renderer, &canvas, &runtime, mode, &context)) {
            return 2 + (int)mode;
        }
    }
    if (!test_io_warning(&renderer, &canvas, &runtime, &context)) {
        return 10;
    }
    if (!gp100_ui_runtime_set_mode(
            &runtime.ui, GP100_UI_MODE_GLOBAL,
            &runtime.preset, &runtime.settings)) {
        return 11;
    }
    runtime.ui.global.view = GP100_GLOBAL_VIEW_EXPRESSION;
    if (!gp100_firmware_renderer_render(
            &renderer, &canvas, &runtime, &context)) {
        return 12;
    }
    runtime.ui.global.view = GP100_GLOBAL_VIEW_FACTORY_RESET;
    gp100_factory_reset_init(&runtime.ui.global.factory_reset);
    if (!gp100_firmware_renderer_render(
            &renderer, &canvas, &runtime, &context)) {
        return 14;
    }
    runtime.ui.global.view =
        GP100_GLOBAL_VIEW_EXPRESSION_CALIBRATION;
    gp100_expression_calibration_init(
        &runtime.ui.global.expression_calibration);
    if (!gp100_firmware_renderer_render(
            &renderer, &canvas, &runtime, &context)) {
        return 15;
    }
    runtime.ui.global.view = GP100_GLOBAL_VIEW_PRESET_REORDER;
    runtime.ui.global.reorder = (gp100_preset_reorder_t){
        .cursor = 1u, .from = 6u, .moving = true
    };
    context.load_preset_name = test_preset_name_loader;
    const uint16_t preview[] = {0u, 6u, 1u, 2u, 3u};
    if (!gp100_firmware_renderer_render(&renderer, &canvas, &runtime, &context) ||
        loaded_count != sizeof(preview) / sizeof(preview[0]) ||
        memcmp(loaded_positions, preview, sizeof(preview)) != 0) {
        return 16;
    }
    if (gp100_firmware_renderer_init(NULL, font) ||
        gp100_firmware_renderer_init(&renderer, NULL) ||
        gp100_firmware_renderer_render(
            NULL, &canvas, &runtime, &context) ||
        gp100_firmware_renderer_render(
            &renderer, NULL, &runtime, &context) ||
        gp100_firmware_renderer_render(
            &renderer, &canvas, NULL, &context)) {
        return 20;
    }
    return 0;
}
