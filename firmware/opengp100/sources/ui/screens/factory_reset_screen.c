#include "factory_reset_screen.h"

#include "ui/render/setting_icons.h"
#include "ui/ui_palette.h"

#include <string.h>

void gp100_factory_reset_init(gp100_factory_reset_state_t *state)
{
    if (state != NULL) {
        memset(state, 0, sizeof(*state));
        state->phase = GP100_FACTORY_RESET_CONFIRM;
        state->total_steps = GP100_FACTORY_RESET_SECTOR_STEPS;
    }
}

bool gp100_factory_reset_select(
    gp100_factory_reset_state_t *state,
    bool reset_selected)
{
    if (state == NULL || state->phase != GP100_FACTORY_RESET_CONFIRM) {
        return false;
    }
    state->reset_selected = reset_selected;
    return true;
}

bool gp100_factory_reset_activate(
    gp100_factory_reset_state_t *state,
    bool *reset_requested,
    bool *exit_requested)
{
    if (state == NULL || reset_requested == NULL || exit_requested == NULL ||
        state->phase != GP100_FACTORY_RESET_CONFIRM) {
        return false;
    }
    *reset_requested = state->reset_selected;
    *exit_requested = !state->reset_selected;
    state->phase = state->reset_selected
                       ? GP100_FACTORY_RESET_REQUESTED
                       : GP100_FACTORY_RESET_CANCELLED;
    return true;
}

bool gp100_factory_reset_begin(
    gp100_factory_reset_state_t *state,
    size_t total_steps)
{
    if (state == NULL ||
        state->phase != GP100_FACTORY_RESET_REQUESTED ||
        total_steps == 0u || total_steps > SIZE_MAX / 100u) {
        return false;
    }
    state->phase = GP100_FACTORY_RESET_PROGRESS;
    state->completed_steps = 0u;
    state->total_steps = total_steps;
    return true;
}

bool gp100_factory_reset_update(
    gp100_factory_reset_state_t *state,
    size_t completed_steps)
{
    if (state == NULL || state->phase != GP100_FACTORY_RESET_PROGRESS ||
        state->total_steps == 0u || completed_steps > state->total_steps ||
        completed_steps < state->completed_steps) {
        return false;
    }
    state->completed_steps = completed_steps;
    if (completed_steps == state->total_steps) {
        state->phase = GP100_FACTORY_RESET_COMPLETE;
    }
    return true;
}

unsigned gp100_factory_reset_percent(
    const gp100_factory_reset_state_t *state)
{
    size_t whole;
    size_t remainder;

    if (state == NULL || state->total_steps == 0u) {
        return 0u;
    }
    if (state->completed_steps >= state->total_steps) {
        return 100u;
    }
    whole = state->completed_steps / state->total_steps;
    remainder = state->completed_steps % state->total_steps;
    return (unsigned)(whole * 100u +
                      (remainder * 100u) / state->total_steps);
}

bool gp100_factory_reset_default_theme(
    gp100_factory_reset_theme_t *theme,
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
    theme->track_rgb565 = GP100_UI_TRACK;
    return true;
}

bool gp100_factory_reset_render(
    gp100_display_canvas_t *canvas,
    const gp100_factory_reset_state_t *state,
    const gp100_factory_reset_theme_t *theme)
{
    if (canvas == NULL || state == NULL || theme == NULL ||
        canvas->width < GP100_UI_LOGICAL_WIDTH ||
        canvas->height < GP100_UI_LOGICAL_HEIGHT ||
        (unsigned)state->phase > GP100_FACTORY_RESET_CANCELLED) {
        return false;
    }
    const gp100_kit_t k = gp100_kit_begin(canvas);
    const bool done = state->phase == GP100_FACTORY_RESET_COMPLETE;
    const uint16_t plain = done ? GP100_UI_SUCCESS : GP100_UI_DANGER, color = gp100_kit_ink(&k, plain);
    gp100_kit_header(&k, NULL, "Factory reset", false, "GLOBAL", GP100_UI_MODE_GLOBAL_COLOR);
    if (state->phase == GP100_FACTORY_RESET_CONFIRM) {
        gp100_setting_icon_draw(&k, GP100_ICON_RESET, 80.0f, 36.0f, 0.85f, color, k.fg, k.bg);
        (void)gp100_kit_text(&k, GP100_KIT_MEDIUM, 80, 62, "Delete all saved changes?", 154, SMOOTH_CENTER, k.fg);
        (void)gp100_kit_text(&k, GP100_KIT_TEXT, 80, 78, "This cannot be undone", 150, SMOOTH_CENTER, k.muted);
        gp100_kit_button(&k, 43, 92, 66, "Cancel", GP100_UI_ACCENT, !state->reset_selected);
        gp100_kit_button(&k, 117, 92, 66, "Reset", GP100_UI_DANGER, state->reset_selected);
        gp100_kit_hint(&k, "[PARA] turn and press");
    } else if (state->phase == GP100_FACTORY_RESET_REQUESTED || state->phase == GP100_FACTORY_RESET_PROGRESS) {
        const unsigned percent = gp100_factory_reset_percent(state);
        char text[8];
        const size_t length = gp100_kit_number(text, percent);
        text[length] = '%';
        text[length + 1u] = '\0';
        gp100_gauge(canvas, 80.5f, 50.5f, 32.0f, 6.0f, 0.0f, 1.0f, k.faint);
        if (percent != 0u) gp100_gauge(canvas, 80.5f, 50.5f, 32.0f, 6.0f, 0.0f, (float)percent / 100.0f, color);
        (void)gp100_kit_text(&k, GP100_KIT_BIG, 80, 44, text, 60, SMOOTH_CENTER, k.fg);
        (void)gp100_kit_text(&k, GP100_KIT_MEDIUM, 80, 90, "Resetting...", 150, SMOOTH_CENTER, k.fg);
        (void)gp100_kit_text(&k, GP100_KIT_TEXT, 80, 107, "Do not disconnect power", 150, SMOOTH_CENTER, k.muted);
    } else if (done) {
        gp100_disc(canvas, 80.0f, 42.0f, 20.0f, color, 255u);
        gp100_thick_line(canvas, 70.0f, 43.0f, 77.5f, 50.5f, 4.0f, k.bg, 255u);
        gp100_thick_line(canvas, 77.5f, 50.5f, 91.0f, 35.0f, 4.0f, k.bg, 255u);
        (void)gp100_kit_text(&k, GP100_KIT_BIG, 80, 78, "Reset complete", 150, SMOOTH_CENTER, k.fg);
        gp100_kit_hint(&k, "[PARA] OK");
    }
    return true;
}
