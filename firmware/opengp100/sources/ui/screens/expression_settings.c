#include "expression_settings.h"

#include "storage/expression_calibration_record.h"
#include "ui/render/setting_icons.h"
#include "ui/ui_palette.h"

#include <string.h>

static const char *const menu_names[GP100_EXPRESSION_MENU_ITEMS] = {
    "VOL Range", "Calibrate", "Test Drive"
};

static bool copy_text(char *destination, size_t capacity, const char *source)
{
    size_t length;

    if (destination == NULL || capacity == 0u || source == NULL) {
        return false;
    }
    length = strlen(source);
    if (length >= capacity) {
        length = capacity - 1u;
    }
    memcpy(destination, source, length);
    destination[length] = '\0';
    return true;
}

static void format_unsigned(char *output, size_t capacity, unsigned value)
{
    char reversed[11];
    size_t count = 0u;
    size_t index = 0u;

    if (capacity == 0u) {
        return;
    }
    do {
        reversed[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value != 0u && count < sizeof(reversed));
    while (count != 0u && index + 1u < capacity) {
        output[index++] = reversed[--count];
    }
    output[index] = '\0';
}

static bool set_control(gp100_expression_control_t *control,
                        const char *label,
                        const char *value)
{
    if (!copy_text(control->label, sizeof(control->label), label) ||
        !copy_text(control->value, sizeof(control->value), value)) {
        return false;
    }
    control->present = true;
    return true;
}

const char *gp100_expression_menu_item_name(
    gp100_expression_menu_item_t item)
{
    if ((unsigned)item >= GP100_EXPRESSION_MENU_ITEMS) {
        return NULL;
    }
    return menu_names[(unsigned)item];
}

static bool fill_volume_range(gp100_expression_settings_snapshot_t *snapshot,
                              const gp100_preset_record_t *preset)
{
    float minimum;
    float maximum;
    char minimum_text[8];
    char maximum_text[8];
    gp100_volume_pedal_position_t position;

    if (!gp100_preset_control_range(preset, GP100_CONTROL_RANGE_VOLUME,
                                   &minimum, &maximum) ||
        !gp100_preset_volume_pedal_position(preset, &position)) {
        return false;
    }
    format_unsigned(minimum_text, sizeof(minimum_text), (unsigned)(minimum + 0.5f));
    format_unsigned(maximum_text, sizeof(maximum_text), (unsigned)(maximum + 0.5f));
    return set_control(&snapshot->controls[0], "Min", minimum_text) &&
           set_control(&snapshot->controls[1], "Position",
                       position == GP100_VOLUME_PEDAL_PRE ? "Pre" : "Post") &&
           set_control(&snapshot->controls[2], "Max", maximum_text);
}

bool gp100_expression_settings_snapshot_from_preset(
    gp100_expression_settings_snapshot_t *snapshot,
    const gp100_preset_record_t *preset,
    gp100_expression_menu_item_t selected_item)
{
    if (snapshot == NULL || preset == NULL ||
        (unsigned)selected_item >= GP100_EXPRESSION_MENU_ITEMS) {
        return false;
    }
    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->selected_item = selected_item;
    switch (selected_item) {
    case GP100_EXPRESSION_VOLUME_RANGE:
        return fill_volume_range(snapshot, preset);
    case GP100_EXPRESSION_CALIBRATE:
        return set_control(&snapshot->controls[1], "", "Enter Setting");
    case GP100_EXPRESSION_TEST_DRIVE:
        return set_control(&snapshot->controls[1], "Learn the pedal", "Start");
    default:
        return false;
    }
}

bool gp100_expression_adjust_volume_range(gp100_preset_record_t *preset,
                                          bool maximum, int step)
{
    float minimum;
    float maximum_value;
    float *selected;

    if (!gp100_preset_control_range(
            preset, GP100_CONTROL_RANGE_VOLUME, &minimum, &maximum_value)) {
        return false;
    }
    selected = maximum ? &maximum_value : &minimum;
    *selected += (float)step;
    if (*selected < 0.0f) {
        *selected = 0.0f;
    } else if (*selected > 99.0f) {
        *selected = 99.0f;
    }
    return gp100_preset_set_control_range(
        preset, GP100_CONTROL_RANGE_VOLUME, minimum, maximum_value);
}

void gp100_expression_calibration_init(
    gp100_expression_calibration_t *calibration)
{
    if (calibration != NULL) {
        memset(calibration, 0, sizeof(*calibration));
        calibration->step = GP100_EXPRESSION_CALIBRATE_HEEL;
    }
}

bool gp100_expression_calibration_advance(
    gp100_expression_calibration_t *calibration,
    uint16_t raw_value,
    bool *committed)
{
    if (calibration == NULL || committed == NULL ||
        (unsigned)calibration->step >
            GP100_EXPRESSION_CALIBRATE_SAVE_FAILED) {
        return false;
    }
    *committed = false;
    switch (calibration->step) {
    case GP100_EXPRESSION_CALIBRATE_HEEL:
        calibration->heel = raw_value;
        calibration->step = GP100_EXPRESSION_CALIBRATE_TOE;
        break;
    case GP100_EXPRESSION_CALIBRATE_TOE:
        calibration->toe = raw_value;
        calibration->step = GP100_EXPRESSION_CALIBRATE_SWITCH;
        break;
    case GP100_EXPRESSION_CALIBRATE_SWITCH: {
        calibration->trigger = raw_value;
        const gp100_expression_calibration_values_t values = {
            calibration->heel, calibration->toe, calibration->trigger
        };
        if (!gp100_expression_calibration_values_are_usable(&values)) {
            calibration->step = GP100_EXPRESSION_CALIBRATE_FAILED;
            break;
        }
        *committed = true;
        break;
    }
    case GP100_EXPRESSION_CALIBRATE_SAVE_FAILED:
        *committed = true;
        break;
    case GP100_EXPRESSION_CALIBRATE_COMPLETE:
        break;
    case GP100_EXPRESSION_CALIBRATE_FAILED:
        gp100_expression_calibration_init(calibration);
        break;
    default:
        return false;
    }
    return true;
}

bool gp100_expression_settings_default_theme(
    gp100_expression_settings_theme_t *theme,
    const gp100_bitmap_font_t *regular_font,
    const gp100_bitmap_font_t *small_font)
{
    if (theme == NULL || regular_font == NULL) {
        return false;
    }
    theme->regular_font = regular_font;
    theme->small_font = small_font != NULL ? small_font : regular_font;
    theme->background_rgb565 = GP100_UI_BACKGROUND;
    theme->foreground_rgb565 = GP100_UI_FOREGROUND;
    theme->selected_rgb565 = GP100_UI_ACCENT;
    theme->panel_rgb565 = GP100_UI_PANEL;
    theme->value_rgb565 = GP100_UI_CONTROL;
    theme->track_rgb565 = GP100_UI_TRACK;
    return true;
}

bool gp100_expression_settings_render(
    gp100_display_canvas_t *canvas,
    const gp100_expression_settings_snapshot_t *snapshot,
    const gp100_expression_settings_theme_t *theme)
{
    static const gp100_setting_icon_t icons[GP100_EXPRESSION_MENU_ITEMS] = {GP100_ICON_EXPRESSION, GP100_ICON_CALIBRATE, GP100_ICON_CAR};
    const uint16_t plain = GP100_UI_MODE_CHAIN_COLOR;
    uint16_t colors[GP100_EXPRESSION_MENU_ITEMS];
    gp100_kit_knob_t knobs[GP100_EXPRESSION_CONTROL_SLOTS] = {{.kind = GP100_KIT_NONE}};

    if (canvas == NULL || snapshot == NULL || theme == NULL ||
        canvas->width < GP100_UI_LOGICAL_WIDTH ||
        canvas->height < GP100_UI_LOGICAL_HEIGHT ||
        (unsigned)snapshot->selected_item >= GP100_EXPRESSION_MENU_ITEMS) {
        return false;
    }
    const gp100_kit_t k = gp100_kit_begin(canvas);
    const int at = (int)snapshot->selected_item;
    (void)gp100_smooth_text(canvas, GP100_KIT_SMALL, 157, 52, "EXP", 40, SMOOTH_RIGHT, gp100_kit_ink(&k, plain));
    for (size_t i = 0u; i < GP100_EXPRESSION_MENU_ITEMS; ++i) colors[i] = plain;
    gp100_kit_ticks(&k, 3, colors, NULL, GP100_EXPRESSION_MENU_ITEMS, (size_t)at);
    for (int item = at - 1; item <= at + 1; item += 2) {
        if (item < 0 || item >= (int)GP100_EXPRESSION_MENU_ITEMS) continue;
        gp100_setting_icon_draw(&k, icons[item], 80.0f + (float)(item - at) * 48.0f, 29.0f, 0.5f,
                                gp100_kit_dim(&k, gp100_kit_ink(&k, plain), 120u), gp100_kit_dim(&k, k.fg, 120u), k.bg);
    }
    gp100_setting_icon_draw(&k, icons[at], 80.0f, 27.0f, at == (int)GP100_EXPRESSION_CALIBRATE ? 0.72f : 0.85f, gp100_kit_ink(&k, plain), k.fg, k.bg);
    gp100_kit_name(&k, menu_names[at], k.fg);
    /* The other two entries only open something. */
    const bool controls = snapshot->selected_item == GP100_EXPRESSION_VOLUME_RANGE;
    for (size_t i = 0u; controls && i < GP100_EXPRESSION_CONTROL_SLOTS; ++i) {
        const gp100_expression_control_t *control = &snapshot->controls[i];
        if (!control->present) continue;
        unsigned percent = 0u;
        const char *digit = control->value;
        while (*digit >= '0' && *digit <= '9') percent = percent * 10u + (unsigned)(*digit++ - '0');
        knobs[i] = (gp100_kit_knob_t){.kind = digit != control->value ? GP100_KIT_DIAL : GP100_KIT_CHOICE,
                                      .label = control->label, .value = control->value, .ratio = (float)percent / 100.0f};
    }
    gp100_kit_knobs(&k, knobs, plain, GP100_KIT_KNOBS);
    gp100_kit_hint(&k, controls ? "[EXIT] back" : "[PARA] open  [EXIT] back");
    return true;
}

bool gp100_expression_calibration_render(
    gp100_display_canvas_t *canvas,
    const gp100_expression_calibration_t *calibration,
    const gp100_expression_settings_theme_t *theme)
{
    static const struct {
        const char *title, *text, *hint;
        float tilt;
    } steps[] = {
        [GP100_EXPRESSION_CALIBRATE_HEEL] = {"Heel all the way down", "Step 1 of 3", "[PARA] next  [EXIT] cancel", -1.0f},
        [GP100_EXPRESSION_CALIBRATE_TOE] = {"Toe all the way down", "Step 2 of 3", "[PARA] next  [EXIT] cancel", 1.0f},
        [GP100_EXPRESSION_CALIBRATE_SWITCH] = {"Press the toe hard", "Step 3 of 3", "[PARA] save  [EXIT] cancel", 1.25f},
        [GP100_EXPRESSION_CALIBRATE_COMPLETE] = {"Calibration saved", "Take a test drive?", "[PARA] yes  [EXIT] no", 0.0f},
        [GP100_EXPRESSION_CALIBRATE_FAILED] = {"Calibration failed", "Try it once more", "[PARA] try again  [EXIT] back", 0.0f},
        [GP100_EXPRESSION_CALIBRATE_SAVE_FAILED] = {"Save failed", "Try it once more", "[PARA] try again  [EXIT] back", 0.0f}
    };

    if (canvas == NULL || calibration == NULL || theme == NULL ||
        canvas->width < GP100_UI_LOGICAL_WIDTH ||
        canvas->height < GP100_UI_LOGICAL_HEIGHT ||
        (unsigned)calibration->step >
            GP100_EXPRESSION_CALIBRATE_SAVE_FAILED) {
        return false;
    }
    const gp100_kit_t k = gp100_kit_begin(canvas);
    const unsigned step = (unsigned)calibration->step;
    const uint16_t plain = step == GP100_EXPRESSION_CALIBRATE_COMPLETE ? GP100_UI_SUCCESS
                           : step > GP100_EXPRESSION_CALIBRATE_COMPLETE ? GP100_UI_DANGER : GP100_UI_MODE_CHAIN_COLOR;
    const uint16_t color = gp100_kit_ink(&k, plain);
    gp100_kit_header(&k, NULL, "Calibrate EXP", false, NULL, 0u);
    gp100_pedal_side_draw(&k, 80.0f, 44.0f, 1.3f, steps[step].tilt, color, k.fg);
    if (step <= GP100_EXPRESSION_CALIBRATE_SWITCH) {         /* where to press */
        const float x = step == GP100_EXPRESSION_CALIBRATE_HEEL ? 53.0f : 107.0f;
        gp100_thick_line(canvas, x, 18.0f, x, 29.0f, 2.4f, k.fg, 255u);
        gp100_thick_line(canvas, x - 4.0f, 25.0f, x, 29.5f, 2.4f, k.fg, 255u);
        gp100_thick_line(canvas, x + 4.0f, 25.0f, x, 29.5f, 2.4f, k.fg, 255u);
        if (step == GP100_EXPRESSION_CALIBRATE_SWITCH) {
            gp100_thick_line(canvas, x - 4.0f, 18.0f, x, 22.5f, 2.4f, k.fg, 255u);
            gp100_thick_line(canvas, x + 4.0f, 18.0f, x, 22.5f, 2.4f, k.fg, 255u);
        }
    }
    (void)gp100_kit_text(&k, GP100_KIT_VALUE, 80, 80, steps[step].title, 152, SMOOTH_CENTER, k.fg);
    (void)gp100_kit_text(&k, GP100_KIT_TEXT, 80, 98, steps[step].text, 152, SMOOTH_CENTER, k.muted);
    gp100_kit_hint(&k, steps[step].hint);
    return true;
}
