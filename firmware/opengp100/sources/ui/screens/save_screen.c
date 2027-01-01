#include "save_screen.h"

#include "play_screen.h"
#include "ui/render/ui_kit.h"
#include "ui/ui_palette.h"

#include <string.h>

const char gp100_save_alphabet[GP100_SAVE_ALPHABET_SIZE + 1u] =
    " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"
    "~!@#$%^&*()_+-={}[];':\",.<>/\\";

static bool valid_state(const gp100_save_screen_state_t *state)
{
    return state != NULL &&
           state->cursor < GP100_SAVE_NAME_CHARACTERS &&
           state->destination < GP100_USER_PRESETS &&
           state->name[GP100_SAVE_NAME_CHARACTERS] == '\0';
}

static void copy_save_name(char destination[GP100_SAVE_NAME_CHARACTERS + 1u],
                           const char *source)
{
    size_t index = 0u;

    while (index < GP100_SAVE_NAME_CHARACTERS &&
           source[index] != '\0') {
        destination[index] = source[index];
        ++index;
    }
    destination[index] = '\0';
    while (++index <= GP100_SAVE_NAME_CHARACTERS) {
        destination[index] = '\0';
    }
}

bool gp100_save_screen_init(
    gp100_save_screen_state_t *state,
    uint16_t current_logical_preset,
    const gp100_preset_record_t *current_preset)
{
    char name[GP100_PRESET_NAME_SIZE + 1u];

    if (state == NULL || current_preset == NULL ||
        current_logical_preset >= GP100_TOTAL_LOGICAL_PRESETS) {
        return false;
    }
    memset(state, 0, sizeof(*state));
    gp100_preset_name(current_preset, name);
    copy_save_name(state->name, name);
    state->destination = current_logical_preset % GP100_USER_PRESETS;
    state->source = state->destination;
    state->return_mode = GP100_UI_MODE_PLAY;
    return true;
}

static uint8_t wrapped_index(uint8_t current, int step, uint8_t count)
{
    int next = (int)current + step % (int)count;
    if (next < 0) {
        next += count;
    } else if (next >= count) {
        next -= count;
    }
    return (uint8_t)next;
}

bool gp100_save_screen_adjust_letter(
    gp100_save_screen_state_t *state,
    int step)
{
    if (!valid_state(state)) {
        return false;
    }
    if (step == 0) {
        return true;
    }
    const char *current = strchr(gp100_save_alphabet, state->name[state->cursor]);
    if (current == NULL || *current == '\0') {
        current = strchr(gp100_save_alphabet, ' ');
    }
    const uint8_t index = wrapped_index((uint8_t)(current - gp100_save_alphabet),
                                       step, GP100_SAVE_ALPHABET_SIZE);
    state->name[state->cursor] = gp100_save_alphabet[index];
    return true;
}

static void extend_to_cursor(gp100_save_screen_state_t *state)
{
    size_t length = strlen(state->name);
    while (length <= state->cursor &&
           length < GP100_SAVE_NAME_CHARACTERS) {
        state->name[length++] = ' ';
        state->name[length] = '\0';
    }
}

bool gp100_save_screen_move_cursor(
    gp100_save_screen_state_t *state,
    int step)
{
    int next;

    if (!valid_state(state)) {
        return false;
    }
    next = (int)state->cursor + step;
    if (next < 0) {
        next = 0;
    } else if (next >= (int)GP100_SAVE_NAME_CHARACTERS) {
        next = (int)GP100_SAVE_NAME_CHARACTERS - 1;
    }
    state->cursor = (uint8_t)next;
    extend_to_cursor(state);
    return true;
}

bool gp100_save_screen_delete(
    gp100_save_screen_state_t *state,
    int direction)
{
    if (!gp100_save_screen_move_cursor(state, direction)) {
        return false;
    }
    state->name[state->cursor] = ' ';
    return true;
}

bool gp100_save_screen_select_destination(
    gp100_save_screen_state_t *state,
    int step)
{
    if (!valid_state(state)) {
        return false;
    }
    state->destination_empty = false;
    state->destination = wrapped_index(
        (uint8_t)state->destination, step, GP100_USER_PRESETS);
    return true;
}

bool gp100_save_screen_prepare_record(
    const gp100_save_screen_state_t *state,
    const gp100_preset_record_t *current_preset,
    gp100_preset_record_t *saved_preset,
    uint32_t *flash_address)
{
    char trimmed[GP100_SAVE_NAME_CHARACTERS + 1u];
    size_t length;

    if (!valid_state(state) || current_preset == NULL ||
        saved_preset == NULL || flash_address == NULL) {
        return false;
    }
    memcpy(trimmed, state->name, sizeof(trimmed));
    length = strlen(trimmed);
    while (length != 0u && trimmed[length - 1u] == ' ') {
        trimmed[--length] = '\0';
    }
    *saved_preset = *current_preset;
    if (!gp100_preset_set_name(saved_preset, trimmed) ||
        !gp100_preset_flash_address(state->destination,
                                         flash_address)) {
        return false;
    }
    gp100_preset_update_crc(saved_preset);
    return true;
}

gp100_save_event_result_t gp100_save_screen_handle_event(
    gp100_save_screen_state_t *state,
    bool *drum_enabled,
    const gp100_event_t *event,
    gp100_ui_mode_t *next_mode)
{
    gp100_ui_control_event_t decoded;
    int step;
    bool changed;

    if (state == NULL || drum_enabled == NULL || event == NULL ||
        next_mode == NULL ||
        !gp100_decode_ui_control_event(event, &decoded)) {
        return GP100_SAVE_EVENT_INVALID;
    }
    if (state->confirming) {
        if (decoded.kind != GP100_UI_CONTROL_BUTTON || decoded.action != GP100_BUTTON_RELEASE)
            return GP100_SAVE_EVENT_UNHANDLED;
        if (decoded.control == GP100_BUTTON_EXIT) {
            state->confirming = false;
            return GP100_SAVE_EVENT_STATE_CHANGED;
        }
        if (decoded.control != GP100_BUTTON_SAVE) return GP100_SAVE_EVENT_UNHANDLED;
        state->confirming = false;
        *next_mode = GP100_UI_MODE_PLAY;
        return GP100_SAVE_EVENT_COMMIT_REQUEST;
    }
    if (decoded.kind == GP100_UI_CONTROL_ENCODER) {
        step = decoded.action == GP100_BUTTON_PRESS ? 1 : -1;
        switch ((gp100_encoder_id_t)decoded.control) {
        case GP100_ENCODER_QUICK_1:
            changed = gp100_save_screen_adjust_letter(state, step);
            break;
        case GP100_ENCODER_QUICK_2:
            changed = gp100_save_screen_move_cursor(state, step);
            break;
        case GP100_ENCODER_QUICK_3:
            return GP100_SAVE_EVENT_UNHANDLED;
        case GP100_ENCODER_PARA:
            changed = gp100_save_screen_select_destination(state, step);
            break;
        default:
            return GP100_SAVE_EVENT_INVALID;
        }
        return changed ? GP100_SAVE_EVENT_STATE_CHANGED
                       : GP100_SAVE_EVENT_INVALID;
    }
    if (decoded.kind != GP100_UI_CONTROL_BUTTON) {
        return GP100_SAVE_EVENT_UNHANDLED;
    }
    if (decoded.control == GP100_BUTTON_EDIT) {
        if (decoded.action == GP100_BUTTON_HOLD) {
            state->edit_held = true;
            if (state->cursor < strlen(state->name)) {
                memmove(state->name + state->cursor, state->name + state->cursor + 1u,
                        strlen(state->name) - state->cursor);
            }
            return GP100_SAVE_EVENT_STATE_CHANGED;
        }
        if (decoded.action == GP100_BUTTON_RELEASE && state->edit_held) {
            state->edit_held = false;
            return GP100_SAVE_EVENT_UNHANDLED;
        }
    }
    if ((decoded.control == GP100_BUTTON_PARA ||
         decoded.control == GP100_BUTTON_SAVE) &&
        decoded.action == GP100_BUTTON_RELEASE) {
        if (state->destination != state->source && !state->destination_empty) {
            state->confirming = true;
            return GP100_SAVE_EVENT_STATE_CHANGED;
        }
        *next_mode = GP100_UI_MODE_PLAY;
        return GP100_SAVE_EVENT_COMMIT_REQUEST;
    }
    if (decoded.control == GP100_BUTTON_DRUM) {
        if (decoded.action == GP100_BUTTON_RELEASE) {
            *drum_enabled = !*drum_enabled;
            return GP100_SAVE_EVENT_DRUM_TOGGLED;
        }
        if (decoded.action == GP100_BUTTON_HOLD) {
            *next_mode = GP100_UI_MODE_DRUM;
            return GP100_SAVE_EVENT_MODE_CHANGED;
        }
        return GP100_SAVE_EVENT_UNHANDLED;
    }
    if (decoded.action != GP100_BUTTON_RELEASE) {
        return GP100_SAVE_EVENT_UNHANDLED;
    }
    if (decoded.control == GP100_BUTTON_FOOTSWITCH_MINUS ||
        decoded.control == GP100_BUTTON_FOOTSWITCH_PLUS) {
        *next_mode = GP100_UI_MODE_PLAY;
    } else if (decoded.control == GP100_BUTTON_EXIT) {
        *next_mode = state->return_mode >= GP100_UI_MODE_PLAY
            ? state->return_mode : GP100_UI_MODE_PLAY;
    } else if (decoded.control == GP100_BUTTON_GLOBAL) {
        *next_mode = GP100_UI_MODE_GLOBAL;
    } else {
        return GP100_SAVE_EVENT_UNHANDLED;
    }
    return GP100_SAVE_EVENT_MODE_CHANGED;
}

bool gp100_save_screen_default_theme(
    gp100_save_screen_theme_t *theme,
    const gp100_bitmap_font_t *large_font,
    const gp100_bitmap_font_t *regular_font,
    const gp100_bitmap_font_t *small_font)
{
    if (theme == NULL || regular_font == NULL) {
        return false;
    }
    theme->large_font = large_font != NULL ? large_font : regular_font;
    theme->regular_font = regular_font;
    theme->small_font = small_font != NULL ? small_font : regular_font;
    theme->background_rgb565 = GP100_UI_BACKGROUND;
    theme->foreground_rgb565 = GP100_UI_FOREGROUND;
    theme->selected_rgb565 = GP100_UI_ACCENT;
    theme->panel_rgb565 = GP100_UI_PANEL;
    theme->cursor_rgb565 = GP100_UI_ACCENT;
    theme->delete_rgb565 = GP100_UI_DANGER;
    return true;
}

bool gp100_save_screen_render(
    gp100_display_canvas_t *canvas,
    const gp100_save_screen_state_t *state,
    const char *destination_name,
    const gp100_save_screen_theme_t *theme)
{
    enum { kCell = 13 };
    char code[GP100_PRESET_CODE_SIZE], other[GP100_PRESET_CODE_SIZE];

    if (canvas == NULL || !valid_state(state) || destination_name == NULL ||
        theme == NULL || canvas->width < GP100_UI_LOGICAL_WIDTH ||
        canvas->height < GP100_UI_LOGICAL_HEIGHT ||
        !gp100_play_screen_patch_code(state->destination, code)) {
        return false;
    }
    const gp100_kit_t k = gp100_kit_begin(canvas);
    const uint16_t red = GP100_UI_MODE_SAVE_COLOR, accent = gp100_kit_ink(&k, GP100_UI_ACCENT);
    gp100_kit_header(&k, NULL, "Save to", false, NULL, 0u);
    (void)gp100_smooth_text(canvas, GP100_KIT_HUGE, 80, 18, code, 100, SMOOTH_CENTER, gp100_kit_ink(&k, red));
    (void)gp100_smooth_text(canvas, GP100_KIT_TEXT, 80, 51, state->destination == state->source ? "this preset" : destination_name,
                            152, SMOOTH_CENTER, k.muted);
    if (state->confirming) {
        gp100_blend_rect(canvas, 0, 14, 160, 114, k.bg, 170u);
        gp100_round_box(canvas, 8.0f, 24.0f, 144.0f, 84.0f, 6.0f, 0.0f, k.panel, 255u);
        gp100_round_box(canvas, 8.0f, 24.0f, 144.0f, 84.0f, 6.0f, 1.5f, gp100_kit_ink(&k, red), 255u);
        char question[24] = "Overwrite ";
        size_t length = 10u;
        for (const char *from = code; *from != '\0'; ++from) question[length++] = *from;
        question[length++] = '?';
        question[length] = '\0';
        (void)gp100_kit_text(&k, GP100_KIT_VALUE, 80, 32, question, 130, SMOOTH_CENTER, gp100_kit_ink(&k, red));
        (void)gp100_smooth_text(canvas, GP100_KIT_VALUE, 80, 50, destination_name, 138, SMOOTH_CENTER, k.muted);
        gp100_thick_line(canvas, 80.0f, 66.0f, 80.0f, 76.0f, 1.6f, k.muted, 255u);
        gp100_thick_line(canvas, 76.0f, 72.5f, 80.0f, 76.5f, 1.6f, k.muted, 255u);
        gp100_thick_line(canvas, 84.0f, 72.5f, 80.0f, 76.5f, 1.6f, k.muted, 255u);
        (void)gp100_smooth_text(canvas, GP100_KIT_VALUE, 80, 86, state->name, 138, SMOOTH_CENTER, k.fg);
        gp100_kit_hint(&k, "[SAVE] overwrite  [EXIT] back");
        return true;
    }
    if (gp100_play_screen_patch_code(wrapped_index((uint8_t)state->destination, -1, GP100_USER_PRESETS), other))
        (void)gp100_kit_text(&k, GP100_KIT_TEXT, 18, 31, other, 40, SMOOTH_CENTER, k.muted);
    if (gp100_play_screen_patch_code(wrapped_index((uint8_t)state->destination, 1, GP100_USER_PRESETS), other))
        (void)gp100_kit_text(&k, GP100_KIT_TEXT, 142, 31, other, 40, SMOOTH_CENTER, k.muted);

    /* The name, one box per letter. */
    const int length = (int)strlen(state->name);
    const int left = 80 - kCell * (int)GP100_SAVE_NAME_CHARACTERS / 2;
    for (int i = 0; i < (int)GP100_SAVE_NAME_CHARACTERS; ++i) {
        const bool here = i == state->cursor;
        const char letter[2] = {i < length ? state->name[i] : ' ', '\0'};
        const int x = left + i * kCell;
        gp100_round_box(canvas, (float)x, 65.0f, (float)kCell - 1.0f, 17.0f, 3.0f, 0.0f, here ? accent : k.panel, 255u);
        (void)gp100_kit_text(&k, GP100_KIT_VALUE, x + kCell / 2, 69, letter, 16, SMOOTH_CENTER, here ? k.bg : k.fg);
    }
    const char current[2] = {state->cursor < length ? state->name[state->cursor] : ' ', '\0'};
    char place[8];
    (void)gp100_kit_number(place, state->cursor + 1u);
    const gp100_kit_knob_t knobs[3] = {
        {GP100_KIT_CHOICE, "Letter", current[0] == ' ' ? "space" : current, 0.0f, 0u},
        {GP100_KIT_CHOICE, "Cursor", place, 0.0f, 0u},
        {GP100_KIT_NONE, NULL, NULL, 0.0f, 0u}
    };
    gp100_kit_knobs(&k, knobs, GP100_UI_ACCENT, 91, 13, 102);
    (void)gp100_kit_text(&k, GP100_KIT_SMALL, 133, 88, "Hold EDIT", 54, SMOOTH_CENTER, k.fg);
    (void)gp100_kit_text(&k, GP100_KIT_TEXT, 133, 102, "Delete", 50, SMOOTH_CENTER, k.muted);
    gp100_kit_hint(&k, "[SAVE] store  [EXIT] cancel");
    return true;
}
