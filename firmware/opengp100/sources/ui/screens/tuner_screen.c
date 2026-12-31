#include "tuner_screen.h"

#include "ui/ui_palette.h"
#include "ui/render/ui_kit.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* The tuner settings word: output mode in the low byte, tuning in the high byte. */
static bool save_tuner_word(const gp100_tuner_model_t *model,
                            gp100_settings_record_t *settings)
{
    if (!gp100_settings_set_i16(
            settings, GP100_SETTINGS_TUNER_MODE,
            (int16_t)((uint16_t)model->output_mode | ((uint16_t)model->tuning << 8)))) {
        return false;
    }
    gp100_settings_update_crc(settings);
    return true;
}

/* Capo, view and the player's own tunings: the extension OGS8 of the settings (storage/settings_record.h). */
static bool save_tuner_extension(const gp100_tuner_model_t *model,
                                 gp100_settings_record_t *settings)
{
    uint8_t *data = settings->bytes + GP100_SETTINGS_TUNER_OFFSET;

    data[0] = model->capo;
    data[1] = model->view;
    if (model->tuning >= GP100_TUNER_OWN_FIRST) {
        const gp100_tuner_tuning_t *tuning = gp100_tuner_tuning(model->tuning);
        data += 2u + (model->tuning - GP100_TUNER_OWN_FIRST) * (1u + GP100_TUNER_MAX_STRINGS);
        data[0] = tuning->string_count;
        memcpy(data + 1, tuning->notes, GP100_TUNER_MAX_STRINGS);
    }
    gp100_settings_update_crc(settings);
    return true;
}

static void load_tuner_extension(gp100_tuner_model_t *model,
                                 const gp100_settings_record_t *settings)
{
    const uint8_t *data = settings->bytes + GP100_SETTINGS_TUNER_OFFSET;

    model->capo = data[0] <= GP100_TUNER_CAPO_MAX ? data[0] : 0u;
    model->view = data[1] < GP100_TUNER_VIEW_COUNT ? data[1] : 0u;
    for (uint8_t own = 0u; own < GP100_TUNER_OWN_COUNT; ++own) {
        const uint8_t *tuning = data + 2u + own * (1u + GP100_TUNER_MAX_STRINGS);
        if (!gp100_tuner_set_own(own, tuning[0], tuning + 1)) {
            (void)gp100_tuner_set_own(own, 0u, NULL);
        }
    }
}

bool gp100_tuner_screen_load_settings(
    gp100_tuner_model_t *model,
    const gp100_settings_record_t *settings)
{
    int16_t word;
    int16_t reference_hz;
    int output_mode;
    int tuning;

    if (model == NULL || settings == NULL ||
        !gp100_settings_get_i16(
            settings, GP100_SETTINGS_TUNER_MODE, &word) ||
        !gp100_settings_get_i16(
            settings, GP100_SETTINGS_TUNER_REFERENCE_HZ,
            &reference_hz)) {
        return false;
    }
    output_mode = (uint16_t)word & 0xffu;
    tuning = (uint16_t)word >> 8;
    if (output_mode > GP100_TUNER_OUTPUT_BYPASS ||
        tuning >= (int)GP100_TUNER_TUNING_COUNT ||
        reference_hz < (int16_t)GP100_TUNER_REFERENCE_MIN_HZ ||
        reference_hz > (int16_t)GP100_TUNER_REFERENCE_MAX_HZ) {
        return false;
    }
    model->menu_open = false;
    model->menu_row = 0u;
    load_tuner_extension(model, settings);
    return gp100_tuner_set_output_mode(
               model, (gp100_tuner_output_mode_t)output_mode) &&
           gp100_tuner_set_reference(model, (uint16_t)reference_hz) &&
           gp100_tuner_set_tuning(model, (uint8_t)tuning);
}

bool gp100_tuner_screen_set(
    gp100_tuner_model_t *model,
    gp100_settings_record_t *settings,
    gp100_tuner_screen_value_t what,
    uint16_t value)
{
    if (model == NULL || settings == NULL || value > INT16_MAX) {
        return false;
    }
    switch (what) {
    case GP100_TUNER_SCREEN_SET_TUNING:
        return value < GP100_TUNER_TUNING_COUNT &&
               gp100_tuner_set_tuning(model, (uint8_t)value) &&
               save_tuner_word(model, settings);
    case GP100_TUNER_SCREEN_SET_OUTPUT_MODE:
        return gp100_tuner_set_output_mode(model, (gp100_tuner_output_mode_t)value) &&
               save_tuner_word(model, settings);
    case GP100_TUNER_SCREEN_SET_REFERENCE_HZ:
        if (!gp100_tuner_set_reference(model, value) ||
            !gp100_settings_set_i16(settings, GP100_SETTINGS_TUNER_REFERENCE_HZ, (int16_t)value)) {
            return false;
        }
        gp100_settings_update_crc(settings);
        return true;
    case GP100_TUNER_SCREEN_SET_CAPO:
        return value <= GP100_TUNER_CAPO_MAX && gp100_tuner_set_capo(model, (uint8_t)value) &&
               save_tuner_extension(model, settings);
    case GP100_TUNER_SCREEN_SET_VIEW:
        return value < GP100_TUNER_VIEW_COUNT && gp100_tuner_set_view(model, (uint8_t)value) &&
               save_tuner_extension(model, settings);
    case GP100_TUNER_SCREEN_SET_OWN_NOTE:
        return gp100_tuner_set_own_note(model, (uint8_t)(value >> 8), (uint8_t)(value & 0xffu)) &&
               save_tuner_extension(model, settings);
    case GP100_TUNER_SCREEN_SET_OWN_STRINGS:
        return value <= GP100_TUNER_MAX_STRINGS && gp100_tuner_set_own_strings(model, (uint8_t)value) &&
               save_tuner_extension(model, settings);
    default:
        return false;
    }
}

bool gp100_tuner_screen_adjust(
    gp100_tuner_model_t *model,
    gp100_settings_record_t *settings,
    gp100_tuner_screen_control_t control,
    bool increase)
{
    int value;

    if (model == NULL || settings == NULL) {
        return false;
    }
    switch (control) {
    case GP100_TUNER_SCREEN_OUTPUT_MODE:
        value = model->output_mode;
        value += increase ? 1 : -1;
        if (value < GP100_TUNER_OUTPUT_MUTE) {
            value = GP100_TUNER_OUTPUT_MUTE;
        } else if (value > GP100_TUNER_OUTPUT_BYPASS) {
            value = GP100_TUNER_OUTPUT_BYPASS;
        }
        return gp100_tuner_screen_set(model, settings, GP100_TUNER_SCREEN_SET_OUTPUT_MODE, (uint16_t)value);
    case GP100_TUNER_SCREEN_REFERENCE_HZ:
        value = model->reference_hz;
        value += increase ? 1 : -1;
        if (value < (int)GP100_TUNER_REFERENCE_MIN_HZ) {
            value = GP100_TUNER_REFERENCE_MIN_HZ;
        } else if (value > (int)GP100_TUNER_REFERENCE_MAX_HZ) {
            value = GP100_TUNER_REFERENCE_MAX_HZ;
        }
        return gp100_tuner_screen_set(model, settings, GP100_TUNER_SCREEN_SET_REFERENCE_HZ, (uint16_t)value);
    default:
        return false;
    }
}

gp100_tuner_screen_mode_result_t
gp100_tuner_screen_handle_mode_event(
    const gp100_event_t *event,
    gp100_ui_mode_t *next_mode)
{
    gp100_ui_control_event_t decoded;

    if (event == NULL || next_mode == NULL ||
        !gp100_decode_ui_control_event(event, &decoded)) {
        return GP100_TUNER_SCREEN_MODE_INVALID;
    }
    if ((decoded.kind == GP100_UI_CONTROL_FOOTSWITCH_PAIR &&
         decoded.action == GP100_BUTTON_RELEASE) ||
        (decoded.kind == GP100_UI_CONTROL_BUTTON &&
         (decoded.action == GP100_BUTTON_RELEASE ||
          (decoded.control == GP100_BUTTON_DRUM &&
           decoded.action == GP100_BUTTON_HOLD)))) {
        *next_mode = GP100_UI_MODE_PLAY;
        return GP100_TUNER_SCREEN_MODE_CHANGED;
    }
    return GP100_TUNER_SCREEN_MODE_UNHANDLED;
}

/* Step a value by one: PARA press wraps round, the knobs stop at the ends. */
static int step_value(int value, int count, int direction, bool wrap)
{
    value += direction;
    if (value < 0) {
        return wrap ? count - 1 : 0;
    }
    if (value >= count) {
        return wrap ? 0 : count - 1;
    }
    return value;
}

/* Change the selected menu row: PARA press = next value (wrapping), a quick knob = up or down. */
static gp100_tuner_screen_event_result_t change_menu_row(
    gp100_tuner_model_t *model,
    gp100_settings_record_t *settings,
    int direction,
    bool wrap)
{
    int value;

    switch (model->menu_row) {
    case 0u:
        value = step_value(model->tuning, (int)GP100_TUNER_TUNING_COUNT, direction, wrap);
        if (value == model->tuning) {
            return GP100_TUNER_SCREEN_EVENT_UNHANDLED;
        }
        return gp100_tuner_screen_set(model, settings, GP100_TUNER_SCREEN_SET_TUNING, (uint16_t)value)
            ? GP100_TUNER_SCREEN_EVENT_SETTINGS_CHANGED
            : GP100_TUNER_SCREEN_EVENT_INVALID;
    case 1u:
        if (model->tuning == GP100_TUNER_TUNING_CHROMATIC) {
            return GP100_TUNER_SCREEN_EVENT_UNHANDLED;
        }
        value = step_value(model->string_manual ? 1 : 0, 2, direction, wrap);
        if ((value == 1) == model->string_manual) {
            return GP100_TUNER_SCREEN_EVENT_UNHANDLED;
        }
        gp100_tuner_set_string_manual(model, value == 1);
        return GP100_TUNER_SCREEN_EVENT_VIEW_CHANGED;
    case 2u:
        if (model->tuning == GP100_TUNER_TUNING_CHROMATIC) {
            return GP100_TUNER_SCREEN_EVENT_UNHANDLED;
        }
        value = step_value(model->capo, (int)GP100_TUNER_CAPO_MAX + 1, direction, wrap);
        if (value == model->capo) {
            return GP100_TUNER_SCREEN_EVENT_UNHANDLED;
        }
        return gp100_tuner_screen_set(model, settings, GP100_TUNER_SCREEN_SET_CAPO, (uint16_t)value)
            ? GP100_TUNER_SCREEN_EVENT_SETTINGS_CHANGED
            : GP100_TUNER_SCREEN_EVENT_INVALID;
    case 3u:
        value = step_value(model->view, (int)GP100_TUNER_VIEW_COUNT, direction, wrap);
        if (value == model->view) {
            return GP100_TUNER_SCREEN_EVENT_UNHANDLED;
        }
        return gp100_tuner_screen_set(model, settings, GP100_TUNER_SCREEN_SET_VIEW, (uint16_t)value)
            ? GP100_TUNER_SCREEN_EVENT_SETTINGS_CHANGED
            : GP100_TUNER_SCREEN_EVENT_INVALID;
    case 4u:
        value = step_value((int)model->output_mode, 3, direction, wrap);
        if (value == (int)model->output_mode) {
            return GP100_TUNER_SCREEN_EVENT_UNHANDLED;
        }
        return gp100_tuner_screen_set(model, settings, GP100_TUNER_SCREEN_SET_OUTPUT_MODE, (uint16_t)value)
            ? GP100_TUNER_SCREEN_EVENT_SETTINGS_CHANGED
            : GP100_TUNER_SCREEN_EVENT_INVALID;
    default:
        value = GP100_TUNER_REFERENCE_MIN_HZ +
                step_value((int)model->reference_hz - (int)GP100_TUNER_REFERENCE_MIN_HZ,
                           (int)(GP100_TUNER_REFERENCE_MAX_HZ - GP100_TUNER_REFERENCE_MIN_HZ + 1u),
                           direction, wrap);
        if (value == (int)model->reference_hz) {
            return GP100_TUNER_SCREEN_EVENT_UNHANDLED;
        }
        return gp100_tuner_screen_set(model, settings, GP100_TUNER_SCREEN_SET_REFERENCE_HZ, (uint16_t)value)
            ? GP100_TUNER_SCREEN_EVENT_SETTINGS_CHANGED
            : GP100_TUNER_SCREEN_EVENT_INVALID;
    }
}

gp100_tuner_screen_event_result_t
gp100_tuner_screen_handle_event(
    gp100_tuner_model_t *model,
    gp100_settings_record_t *settings,
    const gp100_event_t *event,
    gp100_ui_mode_t *next_mode)
{
    gp100_ui_control_event_t decoded;
    gp100_tuner_screen_mode_result_t mode;
    gp100_tuner_screen_control_t control;
    const gp100_tuner_tuning_t *tuning;

    if (model == NULL || settings == NULL || event == NULL ||
        next_mode == NULL ||
        !gp100_decode_ui_control_event(event, &decoded)) {
        return GP100_TUNER_SCREEN_EVENT_INVALID;
    }
    if (decoded.kind == GP100_UI_CONTROL_ENCODER) {
        if (model->menu_open && decoded.control == GP100_ENCODER_PARA) {
            if (decoded.action == GP100_BUTTON_PRESS) {
                if (model->menu_row + 1u < GP100_TUNER_MENU_ROWS) ++model->menu_row;
            } else if (model->menu_row > 0u) {
                --model->menu_row;
            }
            return GP100_TUNER_SCREEN_EVENT_VIEW_CHANGED;
        }
        if (model->menu_open) {
            /* Any quick knob changes the selected row, both ways. */
            return change_menu_row(model, settings,
                                   decoded.action == GP100_BUTTON_PRESS ? 1 : -1, false);
        }
        if (decoded.control == GP100_ENCODER_QUICK_1) {
            control = GP100_TUNER_SCREEN_OUTPUT_MODE;
        } else if (decoded.control == GP100_ENCODER_QUICK_3) {
            control = GP100_TUNER_SCREEN_REFERENCE_HZ;
        } else if (decoded.control == GP100_ENCODER_QUICK_2 && model->tuning >= GP100_TUNER_OWN_FIRST) {
            /* One's own tuning: the note of the string that is chosen, a semitone at a time. */
            const uint8_t string = model->reading.target_string;
            const int note = gp100_tuner_tuning(model->tuning)->notes[string] +
                             (decoded.action == GP100_BUTTON_PRESS ? 1 : -1);
            return gp100_tuner_screen_set(model, settings, GP100_TUNER_SCREEN_SET_OWN_NOTE,
                                          (uint16_t)(string << 8 | note))
                ? GP100_TUNER_SCREEN_EVENT_SETTINGS_CHANGED
                : GP100_TUNER_SCREEN_EVENT_UNHANDLED;
        } else {
            return GP100_TUNER_SCREEN_EVENT_UNHANDLED;
        }
        return gp100_tuner_screen_adjust(
                   model, settings, control,
                   decoded.action == GP100_BUTTON_PRESS)
            ? GP100_TUNER_SCREEN_EVENT_SETTINGS_CHANGED
            : GP100_TUNER_SCREEN_EVENT_INVALID;
    }
    if (decoded.kind == GP100_UI_CONTROL_BUTTON &&
        decoded.action == GP100_BUTTON_RELEASE) {
        if (decoded.control == GP100_BUTTON_EDIT) {
            model->menu_open = !model->menu_open;
            return GP100_TUNER_SCREEN_EVENT_VIEW_CHANGED;
        }
        if (model->menu_open) {
            if (decoded.control == GP100_BUTTON_PARA) {
                return change_menu_row(model, settings, 1, true);
            }
            if (decoded.control == GP100_BUTTON_EXIT) {
                model->menu_open = false;
                return GP100_TUNER_SCREEN_EVENT_VIEW_CHANGED;
            }
            return GP100_TUNER_SCREEN_EVENT_UNHANDLED;
        }
        tuning = gp100_tuner_tuning(model->tuning);
        if ((decoded.control == GP100_BUTTON_FOOTSWITCH_MINUS ||
             decoded.control == GP100_BUTTON_FOOTSWITCH_PLUS) &&
            tuning != NULL && tuning->string_count != 0u) {
            return gp100_tuner_step_string(
                       model, decoded.control == GP100_BUTTON_FOOTSWITCH_MINUS ? -1 : 1)
                ? GP100_TUNER_SCREEN_EVENT_VIEW_CHANGED
                : GP100_TUNER_SCREEN_EVENT_INVALID;
        }
    }
    mode = gp100_tuner_screen_handle_mode_event(event, next_mode);
    if (mode == GP100_TUNER_SCREEN_MODE_CHANGED) {
        return GP100_TUNER_SCREEN_EVENT_MODE_CHANGED;
    }
    if (mode == GP100_TUNER_SCREEN_MODE_UNHANDLED) {
        return GP100_TUNER_SCREEN_EVENT_UNHANDLED;
    }
    return GP100_TUNER_SCREEN_EVENT_INVALID;
}

static const char *output_mode_name(gp100_tuner_output_mode_t mode)
{
    static const char *const names[] = {"Mute", "Thru", "Bypass"};
    uint32_t index = (uint32_t)mode;

    return index <= (uint32_t)GP100_TUNER_OUTPUT_BYPASS
               ? names[index]
               : NULL;
}

bool gp100_tuner_screen_default_theme(
    gp100_tuner_screen_theme_t *theme,
    const gp100_bitmap_font_t *regular_font,
    const gp100_bitmap_font_t *large_font)
{
    if (theme == NULL || regular_font == NULL) {
        return false;
    }
    theme->regular_font = regular_font;
    theme->large_font = large_font != NULL ? large_font : regular_font;
    theme->background_rgb565 = GP100_UI_BACKGROUND;
    theme->foreground_rgb565 = GP100_UI_FOREGROUND;
    theme->status_background_rgb565 = GP100_UI_PANEL;
    theme->control_background_rgb565 = GP100_UI_CONTROL;
    theme->control_foreground_rgb565 = GP100_UI_ACCENT;
    theme->near_marker_rgb565 = GP100_UI_ACCENT;
    theme->far_marker_rgb565 = GP100_UI_DANGER;
    theme->in_tune_rgb565 = GP100_UI_SUCCESS;
    return true;
}

/* ---- Drawing: a ring from -50 cents (lower left) over 0 (top) to +50 (lower right), the note inside it ---- */
#define TUNER_RING_X 80.5f
#define TUNER_RING_Y 56.0f
#define TUNER_RING_RADIUS 40.0f
#define TUNER_RING_LINE 6.0f
#define TUNER_STROBE_BARS 6.0f       /* on the ring; the gaps between them are as wide */

static float magnitude(float value)
{
    return value < 0.0f ? -value : value;
}

static uint16_t cents_colour(const gp100_kit_t *k, float cents)
{
    const float size = magnitude(cents);
    return gp100_kit_ink(k, size <= GP100_TUNER_IN_TUNE_CENTS ? GP100_UI_SUCCESS : size <= 15.0f ? GP100_UI_ACCENT : GP100_UI_DANGER);
}

static int rounded(float value)
{
    return (int)(value < 0.0f ? value - 0.5f : value + 0.5f);
}

/* "-12 cents", "0 cents"; with the strobe "-1.2 cents". */
static void format_cents(char *text, size_t size, float cents, bool tenths)
{
    const int value = rounded(tenths ? cents * 10.0f : cents);

    if (tenths) {
        const int absolute = value < 0 ? -value : value;
        (void)snprintf(text, size, "%s%d.%d cents", value < 0 ? "-" : value > 0 ? "+" : "", absolute / 10, absolute % 10);
    } else if (value == 0) {
        (void)snprintf(text, size, "0 cents");
    } else {
        (void)snprintf(text, size, "%+d cents", value);
    }
}

/* Where `cents` is on the ring, 0 to 1. */
static float ring_place(float cents)
{
    const float shown = cents < -50.0f ? -50.0f : cents > 50.0f ? 50.0f : cents;
    return 0.5f + shown / 100.0f;
}

static void ring_mark(const gp100_kit_t *k, float at, float inner, float outer, float width, uint16_t color)
{
    const float angle = (at - 0.5f) * 4.71239f, x = sinf(angle), y = -cosf(angle);
    gp100_thick_line(k->c, TUNER_RING_X + inner * x, TUNER_RING_Y + inner * y, TUNER_RING_X + outer * x, TUNER_RING_Y + outer * y,
                     width, color, 255u);
}

static void draw_needle(const gp100_kit_t *k, bool sounds, float cents)
{
    const uint16_t color = cents_colour(k, cents);
    const float zone = 0.035f;
    gp100_gauge(k->c, TUNER_RING_X, TUNER_RING_Y, TUNER_RING_RADIUS, TUNER_RING_LINE, 0.0f, 1.0f, k->faint);
    gp100_gauge(k->c, TUNER_RING_X, TUNER_RING_Y, TUNER_RING_RADIUS, TUNER_RING_LINE, 0.5f - zone, 0.5f + zone,
                gp100_mix(GP100_UI_IN_TUNE_ZONE, GP100_UI_SUCCESS, 90u));
    for (int mark = -40; mark <= 40; mark += 10)
        if (mark != 0) ring_mark(k, ring_place((float)mark), 29.5f, 31.0f, 1.4f, k->muted);
    ring_mark(k, 0.5f, 27.5f, 31.0f, 2.0f, gp100_kit_ink(k, GP100_UI_SUCCESS));
    if (!sounds) return;
    const float at = ring_place(cents);
    if (magnitude(cents) > GP100_TUNER_IN_TUNE_CENTS)
        gp100_gauge(k->c, TUNER_RING_X, TUNER_RING_Y, TUNER_RING_RADIUS, TUNER_RING_LINE, at < 0.5f ? at : 0.5f, at < 0.5f ? 0.5f : at, color);
    const float angle = (at - 0.5f) * 4.71239f, middle = TUNER_RING_RADIUS - TUNER_RING_LINE / 2.0f;
    const float x = TUNER_RING_X + middle * sinf(angle), y = TUNER_RING_Y - middle * cosf(angle);
    gp100_disc(k->c, x, y, 6.5f, k->bg, 255u);
    gp100_disc(k->c, x, y, 5.0f, magnitude(cents) <= GP100_TUNER_IN_TUNE_CENTS ? color : k->fg, 255u);
}

/* Two rings of bars that turn to the right when the string is too high, to the left when it is too low, and stand still in tune. The
 * inner ring is GP100_TUNER_STROBE_FINE times as fast: a tenth of a cent is one bar in five seconds. Far off it would only flicker. */
static void draw_strobe(const gp100_kit_t *k, bool sounds, float phase, float cents)
{
    const uint16_t color = cents_colour(k, cents), off = gp100_mix(k->bg, k->faint, 130u);
    const float fine = phase * (float)GP100_TUNER_STROBE_FINE;
    const bool fine_moves = sounds && magnitude(cents) * (float)GP100_TUNER_STROBE_FINE * GP100_TUNER_STROBE_SPEED <= GP100_TUNER_STROBE_FASTEST;
    const float shift[2] = {phase - floorf(phase), fine - floorf(fine)};
    const int size = (int)TUNER_RING_RADIUS + 1;
    for (int j = -size; j <= size; ++j) {
        for (int i = -size; i <= size; ++i) {
            const float dx = (float)i, dy = (float)j + 0.5f, away = sqrtf(dx * dx + dy * dy);
            const int ring = away > 33.0f ? 0 : 1;
            const float inner = ring == 0 ? 33.5f : 28.0f, outer = ring == 0 ? TUNER_RING_RADIUS : 32.0f;
            const float edge = away - inner < outer - away ? away - inner : outer - away;
            if (edge <= -0.5f) continue;
            const float at = (atan2f(dx, -dy) + 2.35619f) / 4.71239f;      /* 0 to 1 over the same three quarters as the needle's ring */
            if (at < 0.0f || at > 1.0f) continue;
            const float bar = at * TUNER_STROBE_BARS - shift[ring] + 1.0f, part = bar - floorf(bar);
            const bool lit = (ring == 0 ? sounds : fine_moves) && part < 0.5f;
            gp100_blend_pixel(k->c, (int)TUNER_RING_X + i, (int)TUNER_RING_Y + j, lit ? color : off,
                              edge >= 0.5f ? 255u : (unsigned)((edge + 0.5f) * 255.0f));
        }
    }
}

/* The note, '#' and octave beside it. */
static void draw_note(const gp100_kit_t *k, uint8_t note_index, bool show_octave, uint16_t color)
{
    char name[3];
    gp100_tuner_note_name(note_index, name);
    const char letter[2] = {name[0], '\0'};
    const int width = gp100_smooth_width(GP100_KIT_HUGE, letter);
    const int x = 80 - width / 2 - (name[1] == '#' ? 3 : 0);
    (void)gp100_smooth_text(k->c, GP100_KIT_HUGE, x, 39, letter, 60, SMOOTH_LEFT, color);
    if (name[1] == '#') (void)gp100_kit_text(k, GP100_KIT_BIG, x + width, 38, "#", 20, SMOOTH_LEFT, color);
    if (show_octave) {
        const char octave[2] = {(char)('0' + (note_index + 4u) / 12u), '\0'};
        (void)gp100_kit_text(k, GP100_KIT_TEXT, x + width + 1, 62, octave, 20, SMOOTH_LEFT, k->muted);
    }
}

/* One box per string, lowest first: the target filled, tuned strings with a green line. */
static void draw_strings(const gp100_kit_t *k, const gp100_tuner_model_t *model, const gp100_tuner_tuning_t *tuning)
{
    const int count = tuning->string_count, pitch = 156 / count, width = pitch - 3 > 24 ? 24 : pitch - 3;
    const int left = (int)GP100_UI_LOGICAL_WIDTH / 2 - pitch * count / 2 + (pitch - width) / 2;
    const uint16_t tuned_color = gp100_kit_ink(k, GP100_UI_SUCCESS);

    for (int string = 0; string < count; ++string) {
        const int x = left + string * pitch;
        const bool target = !gp100_tuner_wants_strum(model) && string == model->reading.target_string;
        const bool tuned = (model->tuned_mask >> string) & 1u;
        char name[3];
        gp100_tuner_note_name(gp100_tuner_string_note(model, (uint8_t)string), name);
        gp100_round_box(k->c, (float)x, 98.0f, (float)width, 15.0f, 4.0f, 0.0f,
                        target ? gp100_kit_ink(k, GP100_UI_MODE_TUNER_COLOR) : k->panel, 255u);
        (void)gp100_kit_text(k, GP100_KIT_TEXT, x + width / 2, 101, name, width, SMOOTH_CENTER,
                                target ? k->bg : tuned ? tuned_color : k->fg);
        if (tuned) gp100_blend_rect(k->c, x + 4, 110, width - 8, 2, target ? gp100_mix(tuned_color, 0u, 110u) : tuned_color, 255u);
    }
}

/* A strum: over each string's box how far it is off, up = too high, with the cents above; a string that was not heard is a dash. */
static void draw_strum(const gp100_kit_t *k, const gp100_tuner_model_t *model)
{
    const int count = gp100_tuner_tuning(model->tuning)->string_count;
    const unsigned sounding = model->strum_shown && model->strum.string_count == count ? model->strum.sounding : 0u;
    const int pitch = 156 / count, left = (int)GP100_UI_LOGICAL_WIDTH / 2 - pitch * count / 2;
    enum { kMiddle = 62 };

    if (sounding == 0u) {
        for (int string = 0; string < count; ++string)
            gp100_blend_rect(k->c, left + string * pitch + pitch / 2 - 1, 22, 2, 70, k->faint, 150u);
        gp100_round_box(k->c, 20.0f, 47.0f, 120.0f, 22.0f, 8.0f, 0.0f, k->panel, 255u);
        (void)gp100_kit_text(k, GP100_KIT_MEDIUM, 80, 53, "Strum all strings", 116, SMOOTH_CENTER, k->fg);
        return;
    }
    gp100_round_box(k->c, 3.0f, kMiddle - 3.0f, 154.0f, 6.0f, 3.0f, 0.0f, GP100_UI_IN_TUNE_ZONE, 255u);
    for (int string = 0; string < count; ++string) {
        const int x = left + string * pitch + pitch / 2;
        const float cents = model->strum.cents[string];
        const float shown = cents < -50.0f ? -50.0f : cents > 50.0f ? 50.0f : cents;
        const uint16_t color = cents_colour(k, cents);
        const float y = (float)kMiddle - shown * 0.5f;
        char number[8];

        gp100_blend_rect(k->c, x - 1, kMiddle - 28, 2, 56, k->faint, 255u);
        if (((sounding >> string) & 1u) == 0u) {
            (void)gp100_kit_text(k, GP100_KIT_TEXT, x, 21, "-", 20, SMOOTH_CENTER, k->muted);
            continue;
        }
        gp100_thick_line(k->c, (float)x, (float)kMiddle, (float)x, y, 5.0f, color, 255u);
        gp100_round_box(k->c, (float)x - 8.0f, y - 2.5f, 16.0f, 5.0f, 2.5f, 0.0f, color, 255u);
        (void)snprintf(number, sizeof(number), rounded(cents) == 0 ? "0" : "%+d", rounded(cents));
        (void)gp100_kit_text(k, GP100_KIT_TEXT, x, 21, number, 26, SMOOTH_CENTER, color);
    }
}

/* The EDIT menu: a sheet over the screen like the drum menu. */
static bool draw_menu(const gp100_kit_t *k, const gp100_tuner_model_t *model)
{
    static const char *const names[GP100_TUNER_MENU_ROWS] = {"Tuning", "String", "Capo", "View", "Output", "Reference"};
    static const char *const output_help[3] = {
        "No sound while tuning", "Effects stay on", "Dry guitar passes"};
    const gp100_tuner_tuning_t *tuning = gp100_tuner_tuning(model->tuning);
    const bool chromatic = tuning == NULL || tuning->string_count == 0u;
    const uint8_t selected = model->menu_row < GP100_TUNER_MENU_ROWS ? model->menu_row : 0u;
    char reference[16];
    char capo[16];
    char strings[3u * GP100_TUNER_MAX_STRINGS + 1u];
    const char *values[GP100_TUNER_MENU_ROWS];
    const char *help;

    (void)snprintf(reference, sizeof(reference), "%u Hz", (unsigned)model->reference_hz);
    (void)snprintf(capo, sizeof(capo), "Fret %u", (unsigned)model->capo);
    values[0] = tuning != NULL ? tuning->name : "?";
    values[1] = chromatic ? "-" : model->string_manual ? "Manual" : "Auto";
    values[2] = chromatic ? "-" : model->capo == 0u ? "Off" : capo;
    values[3] = model->view == GP100_TUNER_VIEW_STROBE ? "Peterson Strobe"
                : model->view == GP100_TUNER_VIEW_STRUM ? "All strings" : "Needle";
    values[4] = output_mode_name(model->output_mode);
    values[5] = reference;
    strings[0] = '\0';
    if (!chromatic) {
        size_t length = 0u;
        for (uint8_t string = 0u; string < tuning->string_count; ++string) {
            char name[3];
            gp100_tuner_note_name(gp100_tuner_string_note(model, string), name);
            length += (size_t)snprintf(strings + length, sizeof(strings) - length, "%s%s",
                                       string == 0u ? "" : " ", name);
        }
    }
    switch (selected) {
    case 0u: help = chromatic ? "Any note" : strings; break;
    case 1u: help = chromatic ? "Pick a tuning first"
                  : model->string_manual ? "FS - and + pick it" : "Nearest string";
        break;
    case 2u: help = chromatic ? "Pick a tuning first" : "Strings sound higher"; break;
    case 3u: help = model->view == GP100_TUNER_VIEW_STROBE ? "Bars stand still in tune"
                  : model->view != GP100_TUNER_VIEW_STRUM ? "50 cents either way"
                  : chromatic ? "Pick a tuning first" : "Strum them all"; break;
    case 4u: help = output_help[model->output_mode <= GP100_TUNER_OUTPUT_BYPASS ? model->output_mode : 0]; break;
    default: help = "Pitch of A"; break;
    }

    for (uint8_t row = 0u; row < GP100_TUNER_MENU_ROWS; ++row) {
        if (values[row] == NULL) {
            return false;
        }
    }
    const gp100_kit_list_t list = {
        .names = names, .values = values, .count = GP100_TUNER_MENU_ROWS, .selected = selected, .help = help,
        .accent = GP100_UI_MODE_TUNER_COLOR, .idle = chromatic ? 6u : 0u
    };
    gp100_kit_header(k, NULL, NULL, false, "TUNER MENU", GP100_UI_MODE_TUNER_COLOR);
    gp100_kit_list(k, &list);
    gp100_kit_hint(k, "Knobs change it  [EXIT] back");
    return true;
}

bool gp100_tuner_screen_render(
    gp100_display_canvas_t *canvas,
    const gp100_tuner_model_t *model,
    const gp100_tuner_screen_theme_t *theme)
{
    const gp100_tuner_tuning_t *tuning;
    char line[40];

    if (canvas == NULL || model == NULL || theme == NULL ||
        canvas->width < GP100_UI_LOGICAL_WIDTH ||
        canvas->height < GP100_UI_LOGICAL_HEIGHT ||
        model->reference_hz < GP100_TUNER_REFERENCE_MIN_HZ ||
        model->reference_hz > GP100_TUNER_REFERENCE_MAX_HZ ||
        output_mode_name(model->output_mode) == NULL ||
        (tuning = gp100_tuner_tuning(model->tuning)) == NULL) {
        return false;
    }
    const gp100_tuner_reading_t *reading = &model->reading;
    const bool strings = tuning->string_count != 0u;
    const bool strobe = model->view == GP100_TUNER_VIEW_STROBE;
    const float cents = reading->target_cents;
    const bool in_tune = reading->valid && magnitude(cents) <= GP100_TUNER_IN_TUNE_CENTS;
    const gp100_kit_t k = gp100_kit_begin(canvas);
    const uint16_t yellow = gp100_kit_ink(&k, GP100_UI_MODE_TUNER_COLOR);

    if (model->menu_open) {
        return draw_menu(&k, model);
    }
    int x = 4;
    if (strings) x += gp100_kit_text(&k, GP100_KIT_TEXT, x, 1, tuning->name, 80, SMOOTH_LEFT, k.fg) + 5;
    if (strings && model->string_manual) (void)gp100_kit_text(&k, GP100_KIT_TEXT, x, 1, "manual", 40, SMOOTH_LEFT, k.muted);
    gp100_kit_header(&k, NULL, NULL, false, "TUNER", GP100_UI_MODE_TUNER_COLOR);

    if (gp100_tuner_wants_strum(model)) {
        draw_strum(&k, model);
    } else {
        if (strobe) draw_strobe(&k, reading->valid, model->strobe, cents);
        else draw_needle(&k, reading->valid, cents);
        if (!reading->valid) {
            if (strings) draw_note(&k, reading->target_note_index, false, k.faint);
            else gp100_round_box(canvas, 67.0f, 52.0f, 26.0f, 5.0f, 2.5f, 0.0f, k.faint, 255u);
            (void)gp100_kit_text(&k, GP100_KIT_TEXT, 80, 87, "Play a string", 100, SMOOTH_CENTER, k.muted);
        } else {
            const bool far = magnitude(cents) > 50.0f;
            draw_note(&k, reading->target_note_index, !strings, in_tune ? cents_colour(&k, cents) : k.fg);
            if (far) {
                char playing[3];
                gp100_tuner_note_name(reading->stable_note_index, playing);
                (void)snprintf(line, sizeof(line), "Playing %s, tune %s", playing, cents > 0.0f ? "down" : "up");
            } else {
                format_cents(line, sizeof(line), cents, strobe);
            }
            (void)gp100_kit_text(&k, GP100_KIT_TEXT, 80, 87, line, 110, SMOOTH_CENTER, cents_colour(&k, cents));
            /* Which way to turn: the left word lights when flat, the right one when sharp. */
            if (!in_tune) {
                (void)gp100_kit_text(&k, GP100_KIT_TEXT, 19, 50, "flat", 30, SMOOTH_CENTER, cents < 0.0f ? cents_colour(&k, cents) : k.faint);
                (void)gp100_kit_text(&k, GP100_KIT_TEXT, 141, 50, "sharp", 34, SMOOTH_CENTER, cents > 0.0f ? cents_colour(&k, cents) : k.faint);
            }
        }
    }
    if (strings && model->capo != 0u) {
        (void)snprintf(line, sizeof(line), "Capo %u", (unsigned)model->capo);
        (void)gp100_kit_text(&k, GP100_KIT_TEXT, 156, gp100_tuner_wants_strum(model) ? 90 : 18, line, 40, SMOOTH_RIGHT, yellow);
    }
    if (strings) {
        draw_strings(&k, model, tuning);
        gp100_kit_hint(&k, model->tuning >= GP100_TUNER_OWN_FIRST ? "[- +] string  Knob 2 note" : "[- +] string  [EDIT] menu");
        return true;
    }
    (void)gp100_kit_text(&k, GP100_KIT_TEXT, 27, 103, output_mode_name(model->output_mode), 50, SMOOTH_CENTER, k.fg);
    (void)snprintf(line, sizeof(line), "A = %u Hz", (unsigned)model->reference_hz);
    (void)gp100_kit_text(&k, GP100_KIT_TEXT, 131, 103, line, 56, SMOOTH_CENTER, k.fg);
    gp100_kit_hint(&k, "[EDIT] menu  [EXIT] play");
    return true;
}
