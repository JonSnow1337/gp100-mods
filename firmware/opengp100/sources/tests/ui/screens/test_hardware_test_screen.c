#include "tests/ui/ui_test.h"
#include "ui/ui_palette.h"
#include "ui/screens/hardware_test_screen.h"

#include <stdio.h>
#include <string.h>

static const gp100_bitmap_font_t empty_font = {
    NULL,
    0u,
    8u,
    5u,
};

int main(void)
{
    uint16_t pixels[GP100_UI_LOGICAL_WIDTH *
                    GP100_UI_LOGICAL_HEIGHT];
    gp100_display_canvas_t canvas;
    gp100_hardware_test_t test;
    gp100_hardware_test_snapshot_t snapshot = {
        "GP100",
        "A",
        "2.1.0",
        440,
        127,
        2u,
        &test,
    };
    gp100_hardware_test_theme_t theme = {
        &empty_font,
        NULL,
        0xffffu,
        0x0000u,
        0x07e0u,
    };

    memset(pixels, 0xa5, sizeof(pixels));
    gp100_hardware_test_reset(&test, true);
    test.encoder_value = 50u;
    test.last_button = GP100_BUTTON_SAVE;
    test.last_button_valid = true;
    test.key_pressed = true;
    if (!gp100_display_canvas_init(
            &canvas, pixels, GP100_UI_LOGICAL_WIDTH,
            GP100_UI_LOGICAL_HEIGHT, GP100_UI_LOGICAL_WIDTH) ||
        !gp100_hardware_test_render(&canvas, &snapshot, &theme)) {
        return 1;
    }
    /* The bar of the turned encoder is half full; "Test complete" is over the rest. */
    if (ui_count(pixels, 72, 33, 83, 6, GP100_UI_SUCCESS) < 200 || ui_count(pixels, 72, 33, 83, 6, GP100_UI_TRACK) < 150) {
        return 2;
    }
    test.completion_visible = true;
    if (!gp100_hardware_test_render(&canvas, &snapshot, &theme) ||
        ui_count(pixels, 6, 40, 148, 40, GP100_UI_PANEL) < 3000) {
        return 2;
    }
    if (gp100_hardware_test_render(NULL, &snapshot, &theme)) {
        return 3;
    }
    canvas.width = 128u;
    if (gp100_hardware_test_render(&canvas, &snapshot, &theme)) {
        return 4;
    }
    memset(pixels, 0, sizeof(pixels));
    if (!gp100_display_canvas_init_rotated(
            &canvas, pixels, 128u, 160u, 128u,
            GP100_DISPLAY_ROTATION_COUNTER_CLOCKWISE) ||
        !gp100_hardware_test_render(&canvas, &snapshot, &theme) ||
        /* logical (80, 45), on the sheet: (x, y) is stored at (127 - y, x) */
        pixels[80u * 128u + 127u - 45u] != GP100_UI_PANEL) {
        return 5;
    }
    return 0;
}
