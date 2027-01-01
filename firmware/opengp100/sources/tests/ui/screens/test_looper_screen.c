#include "tests/ui/ui_test.h"
#include "ui/ui_palette.h"
#include "ui/screens/looper_screen.h"
#include "ui/render/ui_kit.h"

#include <string.h>

static const gp100_bitmap_font_t empty_font = {
    NULL,
    0u,
    8u,
    5u,
};

/* The two cards say what a press of each footswitch does now; NULL = nothing. */
static bool cards_say(const gp100_display_canvas_t *canvas, const gp100_looper_screen_snapshot_t *snapshot,
                      const gp100_looper_screen_theme_t *theme, const char *minus, const char *plus, const char *hold)
{
    gp100_display_canvas_t copy = *canvas;
    if (!gp100_looper_screen_render(&copy, snapshot, theme)) return false;
    const gp100_kit_t k = gp100_kit_over(&copy);
    const uint16_t *pixels = canvas->pixels;
    if (!ui_says(pixels, GP100_KIT_VALUE, 50, 67, 52, SMOOTH_CENTER, minus, k.fg)) return false;
    if (plus == NULL) {                                   /* an empty card: one color beside the ring */
        return ui_count(pixels, 100, 63, 54, 16, pixels[71 * 160 + 120]) == 54 * 16;
    }
    if (hold != NULL) {                                   /* two small lines */
        return ui_says(pixels, GP100_KIT_SMALL, 127, 63, 54, SMOOTH_CENTER, plus, k.fg) &&
               ui_says(pixels, GP100_KIT_SMALL, 127, 73, 54, SMOOTH_CENTER, hold, k.fg);
    }
    if (strcmp(plus, "Hold: clear") == 0) return ui_says(pixels, GP100_KIT_SMALL, 129, 68, 54, SMOOTH_CENTER, plus, k.fg);
    return ui_says(pixels, GP100_KIT_VALUE, 128, 67, 52, SMOOTH_CENTER, plus, k.fg);
}

/* Every state of the Looper, in the dark theme and in a light one. */
static int test_cards(void)
{
    static int32_t storage[1000];
    static uint16_t pixels[GP100_UI_LOGICAL_WIDTH * GP100_UI_LOGICAL_HEIGHT];
    gp100_display_canvas_t canvas;
    gp100_looper_engine_t engine;
    gp100_looper_screen_theme_t theme;
    gp100_looper_screen_snapshot_t snapshot = {.engine = &engine, .preset_name = "It's GP-100"};
    const uint16_t background = gp100_ui_colors[GP100_UI_COLOR_BACKGROUND], foreground = gp100_ui_colors[GP100_UI_COLOR_FOREGROUND];

    if (!gp100_looper_init(&engine, storage, sizeof(storage) / sizeof(storage[0]), GP100_LOOPER_PRE_EFFECTS, 90u, 80u) ||
        !gp100_display_canvas_init(&canvas, pixels, GP100_UI_LOGICAL_WIDTH, GP100_UI_LOGICAL_HEIGHT, GP100_UI_LOGICAL_WIDTH) ||
        !gp100_looper_screen_default_theme(&theme, &empty_font, NULL)) {
        return 60;
    }
    for (int light = 0; light < 2; ++light) {
        if (light != 0) {
            gp100_ui_colors[GP100_UI_COLOR_BACKGROUND] = GP100_UI_RGB565(248, 244, 232);
            gp100_ui_colors[GP100_UI_COLOR_FOREGROUND] = GP100_UI_RGB565(20, 20, 28);
        }
        engine.state = GP100_LOOPER_IDLE;
        engine.recorded_samples = 0u;
        engine.undo_ready = false;
        engine.count_in_wait = false;
        snapshot.menu.value[GP100_LOOP_DRUMS_ROW_AFTER_REC] = 0u;
        if (!cards_say(&canvas, &snapshot, &theme, "REC", NULL, NULL)) return 61;
        engine.state = GP100_LOOPER_RECORDING;
        engine.recorded_samples = 400u;
        if (!cards_say(&canvas, &snapshot, &theme, "PLAY", "STOP", NULL)) return 62;
        snapshot.menu.value[GP100_LOOP_DRUMS_ROW_AFTER_REC] = 1u;
        if (!cards_say(&canvas, &snapshot, &theme, "DUB", "STOP", NULL)) return 63;
        engine.state = GP100_LOOPER_PLAYING;
        if (!cards_say(&canvas, &snapshot, &theme, "DUB", "STOP", NULL)) return 64;
        engine.state = GP100_LOOPER_OVERDUBBING;                /* a loop too long to undo */
        if (!cards_say(&canvas, &snapshot, &theme, "PLAY", "STOP", NULL)) return 65;
        engine.undo_ready = true;
        engine.undo_done = engine.undo_requested = false;
        if (!cards_say(&canvas, &snapshot, &theme, "PLAY", "STOP", "Hold: undo")) return 66;
        engine.state = GP100_LOOPER_PLAYING;
        if (!cards_say(&canvas, &snapshot, &theme, "DUB", "STOP", "Hold: undo")) return 67;
        engine.undo_requested = true;                           /* asked for: the card says Redo at once */
        if (!cards_say(&canvas, &snapshot, &theme, "DUB", "STOP", "Hold: redo")) return 68;
        engine.undo_requested = false;                          /* and stays when it is done */
        engine.undo_done = true;
        if (!cards_say(&canvas, &snapshot, &theme, "DUB", "STOP", "Hold: redo")) return 71;
        engine.undo_requested = true;                           /* asked back */
        if (!cards_say(&canvas, &snapshot, &theme, "DUB", "STOP", "Hold: undo")) return 72;
        engine.state = GP100_LOOPER_STOPPED;
        if (!cards_say(&canvas, &snapshot, &theme, "PLAY", "Hold: clear", NULL)) return 69;
        engine.count_in_wait = true;
        if (!cards_say(&canvas, &snapshot, &theme, "CANCEL", "CANCEL", NULL)) return 70;
    }
    gp100_ui_colors[GP100_UI_COLOR_BACKGROUND] = background;
    gp100_ui_colors[GP100_UI_COLOR_FOREGROUND] = foreground;
    return 0;
}

int main(void)
{
    static int32_t storage[1000];
    const int cards = test_cards();
    if (cards != 0) {
        return cards;
    }
    uint16_t pixels[GP100_UI_LOGICAL_WIDTH *
                    GP100_UI_LOGICAL_HEIGHT];
    gp100_display_canvas_t canvas;
    gp100_looper_engine_t engine;
    gp100_looper_screen_theme_t theme;
    gp100_looper_screen_snapshot_t snapshot = {
        .engine = &engine,
        .preset_name = "It's GP-100",
    };
    gp100_loop_drums_menu_t menu = {false, 0u};
    gp100_settings_record_t settings;
    uint16_t preset_index = 0u;
    bool changed;
    bool pair_release_guard = false;
    bool clear_feedback;
    bool drum_enabled = false;
    gp100_ui_mode_t next_mode = GP100_UI_MODE_LOOPER;
    gp100_event_t event = {0u, 0u};

    memset(pixels, 0xa5, sizeof(pixels));
    memset(&settings, 0, sizeof(settings));
    if (!gp100_looper_init(
            &engine, storage, sizeof(storage) / sizeof(storage[0]),
            GP100_LOOPER_PRE_EFFECTS, 90u, 80u) ||
        !gp100_display_canvas_init(
            &canvas, pixels, GP100_UI_LOGICAL_WIDTH,
            GP100_UI_LOGICAL_HEIGHT, GP100_UI_LOGICAL_WIDTH) ||
        !gp100_looper_screen_default_theme(
            &theme, &empty_font, NULL) ||
        !gp100_looper_screen_render(&canvas, &snapshot, &theme)) {
        return 1;
    }
    if (strcmp(gp100_looper_screen_status(&snapshot), "Empty") != 0 ||
        ui_count(pixels, 4, 34, 152, 8, GP100_UI_TRACK) < 1000 ||        /* the empty bar */
        ui_count(pixels, 4, 34, 152, 8, GP100_UI_DANGER) != 0 ||
        ui_count(pixels, 3, 66, 2, 10, GP100_UI_DANGER) != 10) {        /* footswitch - records: a red card */
        return 2;
    }

    engine.state = GP100_LOOPER_RECORDING;
    engine.recorded_samples = 500u;
    if (!gp100_looper_screen_render(&canvas, &snapshot, &theme) ||
        strcmp(gp100_looper_screen_status(&snapshot), "Recording") !=
            0 ||
        ui_count(pixels, 4, 34, 152, 8, GP100_UI_DANGER) < 30 ||        /* the bar fills in red */
        ui_count(pixels, 3, 66, 2, 10, GP100_UI_PLAYBACK) != 10) {      /* and the next press plays */
        return 3;
    }
    snapshot.menu.value[GP100_LOOP_DRUMS_ROW_AFTER_REC] = 1u;           /* After rec: Overdub */
    if (!gp100_looper_screen_render(&canvas, &snapshot, &theme) || ui_count(pixels, 3, 66, 2, 10, GP100_UI_DANGER) != 10) {
        return 3;
    }
    engine.count_in_wait = true;                                        /* either footswitch calls it off */
    if (!gp100_looper_screen_render(&canvas, &snapshot, &theme) || ui_count(pixels, 3, 66, 2, 10, GP100_UI_MODE_DRUM_COLOR) != 10 ||
        ui_count(pixels, 81, 66, 2, 10, GP100_UI_MODE_DRUM_COLOR) != 10) {
        return 3;
    }
    engine.count_in_wait = false;
    snapshot.clear_feedback = true;
    if (strcmp(gp100_looper_screen_status(&snapshot), "Clean") != 0) {
        return 4;
    }
    snapshot.clear_feedback = false;
    engine.state = GP100_LOOPER_IDLE;
    engine.recorded_samples = 0u;
    if (!gp100_looper_screen_adjust(
            &engine, &settings, &preset_index,
            GP100_LOOPER_SCREEN_RECORD_LEVEL, true, 20u) ||
        engine.record_level_target != 99u ||
        !gp100_looper_screen_adjust(
            &engine, &settings, &preset_index,
            GP100_LOOPER_SCREEN_PLAYBACK_LEVEL, false, 90u) ||
        engine.playback_level_target != 0u ||
        !gp100_settings_validate(&settings) ||
        !gp100_looper_screen_adjust(
            &engine, &settings, &preset_index,
            GP100_LOOPER_SCREEN_PRESET, false, 7u) ||
        preset_index != 197u ||
        !gp100_looper_screen_adjust(
            &engine, &settings, &preset_index,
            GP100_LOOPER_SCREEN_PRESET, true, 7u) ||
        preset_index != 0u) {
        return 5;
    }
    if (!gp100_looper_screen_handle_footswitch(
            &engine, GP100_LOOPER_FOOTSWITCH_RECORD_PLAY,
            false, &changed, &clear_feedback) ||
        !changed || clear_feedback ||
        engine.state != GP100_LOOPER_RECORDING) {
        return 6;
    }
    engine.recorded_samples = 4u;
    if (!gp100_looper_screen_handle_footswitch(
            &engine, GP100_LOOPER_FOOTSWITCH_RECORD_PLAY,
            false, &changed, &clear_feedback) ||
        engine.state != GP100_LOOPER_PLAYING ||
        !gp100_looper_screen_handle_footswitch(
            &engine, GP100_LOOPER_FOOTSWITCH_RECORD_PLAY,
            false, &changed, &clear_feedback) ||
        engine.state != GP100_LOOPER_OVERDUBBING ||
        !gp100_looper_screen_handle_footswitch(
            &engine, GP100_LOOPER_FOOTSWITCH_STOP_CLEAR,
            false, &changed, &clear_feedback) ||
        !changed || engine.state != GP100_LOOPER_STOPPED ||
        !gp100_looper_screen_handle_footswitch(
            &engine, GP100_LOOPER_FOOTSWITCH_RECORD_PLAY,
            false, &changed, &clear_feedback) ||
        engine.state != GP100_LOOPER_PLAYING ||
        !gp100_looper_screen_handle_footswitch(
            &engine, GP100_LOOPER_FOOTSWITCH_STOP_CLEAR,
            true, &changed, &clear_feedback) ||
        !changed || !clear_feedback ||
        engine.state != GP100_LOOPER_IDLE ||
        engine.recorded_samples != 0u) {
        return 7;
    }
    engine.recorded_samples = 4u;
    engine.state = GP100_LOOPER_STOPPED;
    if (!gp100_looper_screen_adjust(
            &engine, &settings, &preset_index,
            GP100_LOOPER_SCREEN_POSITION, false, 1u) ||
        engine.position != GP100_LOOPER_POST_EFFECTS ||
        engine.recorded_samples != 0u ||
        engine.state != GP100_LOOPER_IDLE ||
        !gp100_settings_validate(&settings)) {
        return 8;
    }
    event.code = gp100_encoder_event_code(
        GP100_ENCODER_QUICK_3, true, 5u);
    if (gp100_looper_screen_handle_event(
            &engine, &settings, &preset_index, &drum_enabled, &menu,
            &event, &pair_release_guard, &clear_feedback, &next_mode) !=
            GP100_LOOPER_EVENT_SETTINGS_CHANGED ||
        engine.playback_level_target != 5u) {
        return 9;
    }
    /* A plain looper first: drums out of the loop, no count-in. */
    (void)gp100_settings_set_i16(&settings, GP100_SETTINGS_LOOPER_DRUMS_OUT, 1);
    event.code = gp100_button_event_code(
        GP100_BUTTON_FOOTSWITCH_MINUS, GP100_BUTTON_PRESS);
    if (gp100_looper_screen_handle_event(
            &engine, &settings, &preset_index, &drum_enabled, &menu,
            &event, &pair_release_guard, &clear_feedback, &next_mode) !=
            GP100_LOOPER_EVENT_ENGINE_ACTION ||
        engine.state != GP100_LOOPER_RECORDING || engine.count_in_wait) {
        return 10;
    }
    engine.recorded_samples = 4u;
    event.code = gp100_button_event_code(
        GP100_BUTTON_FOOTSWITCH_PLUS, GP100_BUTTON_PRESS);
    if (gp100_looper_screen_handle_event(
            &engine, &settings, &preset_index, &drum_enabled, &menu,
            &event, &pair_release_guard, &clear_feedback, &next_mode) !=
            GP100_LOOPER_EVENT_ENGINE_ACTION ||
        engine.state != GP100_LOOPER_STOPPED) {
        return 11;
    }
    /* That press began while the loop ran: holding it does not clear. */
    event.code = gp100_button_event_code(
        GP100_BUTTON_FOOTSWITCH_PLUS, GP100_BUTTON_HOLD);
    if (gp100_looper_screen_handle_event(
            &engine, &settings, &preset_index, &drum_enabled, &menu,
            &event, &pair_release_guard, &clear_feedback, &next_mode) !=
            GP100_LOOPER_EVENT_UNHANDLED ||
        clear_feedback || engine.state != GP100_LOOPER_STOPPED || engine.recorded_samples == 0u) {
        return 12;
    }
    /* The card keeps saying STOP under that foot, and says what a new hold does when it has come up. */
    if (!cards_say(&canvas, &snapshot, &theme, "PLAY", "STOP", NULL)) return 17;
    event.code = gp100_button_event_code(GP100_BUTTON_FOOTSWITCH_PLUS, GP100_BUTTON_RELEASE);
    if (gp100_looper_screen_handle_event(
            &engine, &settings, &preset_index, &drum_enabled, &menu,
            &event, &pair_release_guard, &clear_feedback, &next_mode) != GP100_LOOPER_EVENT_MENU_CHANGED ||
        !cards_say(&canvas, &snapshot, &theme, "PLAY", "Hold: clear", NULL)) {
        return 17;
    }
    /* A new press on the stopped loop, held, clears it. */
    event.code = gp100_button_event_code(GP100_BUTTON_FOOTSWITCH_PLUS, GP100_BUTTON_PRESS);
    if (gp100_looper_screen_handle_event(
            &engine, &settings, &preset_index, &drum_enabled, &menu,
            &event, &pair_release_guard, &clear_feedback, &next_mode) !=
            GP100_LOOPER_EVENT_ENGINE_ACTION || engine.state != GP100_LOOPER_STOPPED) {
        return 12;
    }
    event.code = gp100_button_event_code(GP100_BUTTON_FOOTSWITCH_PLUS, GP100_BUTTON_HOLD);
    if (gp100_looper_screen_handle_event(
            &engine, &settings, &preset_index, &drum_enabled, &menu,
            &event, &pair_release_guard, &clear_feedback, &next_mode) !=
            GP100_LOOPER_EVENT_ENGINE_ACTION ||
        !clear_feedback || engine.state != GP100_LOOPER_IDLE || engine.recorded_samples != 0u) {
        return 12;
    }
    event.code = gp100_button_event_code(
        GP100_BUTTON_DRUM, GP100_BUTTON_RELEASE);
    if (gp100_looper_screen_handle_event(
            &engine, &settings, &preset_index, &drum_enabled, &menu,
            &event, &pair_release_guard, &clear_feedback, &next_mode) !=
            GP100_LOOPER_EVENT_DRUM_TOGGLED || drum_enabled || !gp100_looper_drums_in(&settings)) {
        /* Empty looper: DRUM puts the drums in the loop; they sound with REC, not now. */
        return 13;
    }
    event.code = gp100_button_event_code(
        GP100_BUTTON_EXIT, GP100_BUTTON_PRESS);
    if (gp100_looper_screen_handle_event(
            &engine, &settings, &preset_index, &drum_enabled, &menu,
            &event, &pair_release_guard, &clear_feedback, &next_mode) !=
            GP100_LOOPER_EVENT_MODE_CHANGED ||
        next_mode != GP100_UI_MODE_PLAY) {
        return 14;
    }
    event.code = gp100_button_event_code(
        GP100_BUTTON_GLOBAL, GP100_BUTTON_RELEASE);
    if (gp100_looper_screen_handle_event(
            &engine, &settings, &preset_index, &drum_enabled, &menu,
            &event, &pair_release_guard, &clear_feedback, &next_mode) !=
            GP100_LOOPER_EVENT_MODE_CHANGED ||
        next_mode != GP100_UI_MODE_GLOBAL) {
        return 14;
    }
    pair_release_guard = true;
    next_mode = GP100_UI_MODE_LOOPER;
    event.code = UINT32_C(0x40000000);
    if (gp100_looper_screen_handle_event(
            &engine, &settings, &preset_index, &drum_enabled, &menu,
            &event, &pair_release_guard, &clear_feedback, &next_mode) !=
            GP100_LOOPER_EVENT_PAIR_RELEASE_GUARDED ||
        pair_release_guard || next_mode != GP100_UI_MODE_LOOPER ||
        gp100_looper_screen_handle_event(
            &engine, &settings, &preset_index, &drum_enabled, &menu,
            &event, &pair_release_guard, &clear_feedback, &next_mode) !=
            GP100_LOOPER_EVENT_MODE_CHANGED ||
        next_mode != GP100_UI_MODE_PLAY) {
        return 16;
    }
    event.code = gp100_button_event_code(
        GP100_BUTTON_PARA, GP100_BUTTON_RELEASE);
    if (gp100_looper_screen_handle_event(
            &engine, &settings, &preset_index, &drum_enabled, &menu,
            &event, &pair_release_guard, &clear_feedback, &next_mode) !=
            GP100_LOOPER_EVENT_SETTINGS_CHANGED || engine.sync_grid != 1u ||
        !gp100_settings_validate(&settings) ||
        gp100_looper_screen_handle_event(
            NULL, &settings, &preset_index, &drum_enabled, &menu,
            &event, &pair_release_guard, &clear_feedback, &next_mode) !=
            GP100_LOOPER_EVENT_INVALID) {
        return 15;
    }
    snapshot.logical_preset_index = 198u;
    if (gp100_looper_screen_render(&canvas, &snapshot, &theme) ||
        gp100_looper_screen_default_theme(NULL, &empty_font, NULL) ||
        gp100_looper_screen_adjust(
            NULL, &settings, &preset_index,
            GP100_LOOPER_SCREEN_PRESET, true, 1u) ||
        gp100_looper_screen_handle_footswitch(
            NULL, GP100_LOOPER_FOOTSWITCH_RECORD_PLAY,
            false, NULL, NULL) ||
        gp100_looper_screen_handle_footswitch(
            &engine, GP100_LOOPER_FOOTSWITCH_RECORD_PLAY,
            true, NULL, NULL)) {
        return 16;
    }
    /* Drums follow the loop (Boss style): REC starts them (count-in first), a cancel, STOP and
     * CLEAR stop them, PLAY brings them back; DRUM only says whether they are in the loop. */
    {
        gp100_looper_engine_t fresh;
        gp100_looper_screen_snapshot_t fresh_snapshot = {.engine = &fresh, .preset_name = "It's GP-100"};
        uint8_t follow = 0u;

        if (!gp100_looper_init(&fresh, storage, sizeof(storage) / sizeof(storage[0]),
                               GP100_LOOPER_POST_EFFECTS, 99u, 99u) ||
            !gp100_settings_set_i16(&settings, GP100_SETTINGS_DRUM_COUNT_IN, 1) ||
            !gp100_settings_set_i16(&settings, GP100_SETTINGS_LOOPER_DRUMS_OUT, 0)) {
            return 30;
        }
        drum_enabled = false;
        if (gp100_looper_screen_follow_drums(&fresh, &settings, &follow, &drum_enabled) || follow == 0u) {
            return 30;
        }
        event.code = gp100_button_event_code(GP100_BUTTON_FOOTSWITCH_MINUS, GP100_BUTTON_PRESS);
        if (gp100_looper_screen_handle_event(&fresh, &settings, &preset_index, &drum_enabled, &menu, &event,
                                             &pair_release_guard, &clear_feedback, &next_mode) !=
                GP100_LOOPER_EVENT_ENGINE_ACTION ||
            !fresh.count_in_wait || fresh.state != GP100_LOOPER_RECORDING ||
            !gp100_looper_screen_follow_drums(&fresh, &settings, &follow, &drum_enabled) || !drum_enabled ||
            strcmp(gp100_looper_screen_status(&fresh_snapshot), "Count-in") != 0 ||
            !gp100_looper_screen_render(&canvas, &fresh_snapshot, &theme)) {
            return 31;
        }
        /* A second press during the count-in cancels it, and the drums stop again.
         * (A quick second tap arrives as DOUBLE_PRESS: the looper takes it as a press.) */
        event.code = gp100_button_event_code(GP100_BUTTON_FOOTSWITCH_MINUS, GP100_BUTTON_DOUBLE_PRESS);
        if (gp100_looper_screen_handle_event(&fresh, &settings, &preset_index, &drum_enabled, &menu, &event,
                                             &pair_release_guard, &clear_feedback, &next_mode) !=
                GP100_LOOPER_EVENT_ENGINE_ACTION ||
            fresh.count_in_wait || fresh.state != GP100_LOOPER_IDLE || fresh.recorded_samples != 0u ||
            !gp100_looper_screen_follow_drums(&fresh, &settings, &follow, &drum_enabled) || drum_enabled) {
            return 32;
        }
        /* Count-in off, drums in: the take still waits, for the drums to start from the top. */
        event.code = gp100_button_event_code(GP100_BUTTON_FOOTSWITCH_MINUS, GP100_BUTTON_PRESS);
        if (!gp100_settings_set_i16(&settings, GP100_SETTINGS_DRUM_COUNT_IN, 0) ||
            gp100_looper_screen_handle_event(&fresh, &settings, &preset_index, &drum_enabled, &menu, &event,
                                             &pair_release_guard, &clear_feedback, &next_mode) !=
                GP100_LOOPER_EVENT_ENGINE_ACTION ||
            !fresh.count_in_wait || fresh.state != GP100_LOOPER_RECORDING ||
            !gp100_looper_screen_follow_drums(&fresh, &settings, &follow, &drum_enabled) || !drum_enabled) {
            return 33;
        }
        /* The audio callback ends the wait; a Sync grid makes it a synced take from beat 1. */
        fresh.sync_grid = 1u;
        fresh.recorded_samples = 64u;
        gp100_looper_count_in_done(&fresh, true);
        if (fresh.count_in_wait || !fresh.synced_loop || fresh.recorded_samples != 0u ||
            fresh.state != GP100_LOOPER_RECORDING) {
            return 34;
        }
        /* STOP stops the drums, PLAY brings them back, CLEAR stops them. */
        fresh.state = GP100_LOOPER_STOPPED;
        fresh.recorded_samples = 4800u;
        if (!gp100_looper_screen_follow_drums(&fresh, &settings, &follow, &drum_enabled) || drum_enabled) {
            return 35;
        }
        fresh.state = GP100_LOOPER_PLAYING;
        if (!gp100_looper_screen_follow_drums(&fresh, &settings, &follow, &drum_enabled) || !drum_enabled) {
            return 36;
        }
        fresh.state = GP100_LOOPER_IDLE;
        if (!gp100_looper_screen_follow_drums(&fresh, &settings, &follow, &drum_enabled) || drum_enabled) {
            return 37;
        }
        /* DRUM out of the loop (saved): a new take, with no count-in, is a plain one. */
        fresh.recorded_samples = 0u;
        event.code = gp100_button_event_code(GP100_BUTTON_DRUM, GP100_BUTTON_RELEASE);
        if (gp100_looper_screen_handle_event(&fresh, &settings, &preset_index, &drum_enabled, &menu, &event,
                                             &pair_release_guard, &clear_feedback, &next_mode) !=
                GP100_LOOPER_EVENT_DRUM_TOGGLED || gp100_looper_drums_in(&settings) || drum_enabled) {
            return 38;
        }
        event.code = gp100_button_event_code(GP100_BUTTON_FOOTSWITCH_MINUS, GP100_BUTTON_PRESS);
        if (gp100_looper_screen_handle_event(&fresh, &settings, &preset_index, &drum_enabled, &menu, &event,
                                             &pair_release_guard, &clear_feedback, &next_mode) !=
                GP100_LOOPER_EVENT_ENGINE_ACTION || fresh.count_in_wait ||
            fresh.state != GP100_LOOPER_RECORDING ||
            gp100_looper_screen_follow_drums(&fresh, &settings, &follow, &drum_enabled) || drum_enabled) {
            return 39;
        }
        (void)gp100_settings_set_i16(&settings, GP100_SETTINGS_LOOPER_DRUMS_OUT, 1);   /* plain looper below */
        fresh.sync_grid = 0u;
        drum_enabled = false;
    }
    /* EDIT opens the menu; EXIT press does not leave the screen; PARA turns pick rows. */
    {
        gp100_looper_engine_t fresh;
        gp100_looper_screen_snapshot_t menu_snapshot = {.engine = &fresh, .preset_name = "It's GP-100"};
        int16_t value = -1;

        if (!gp100_looper_init(&fresh, storage, sizeof(storage) / sizeof(storage[0]),
                               GP100_LOOPER_POST_EFFECTS, 99u, 99u) ||
            !gp100_settings_set_i16(&settings, GP100_SETTINGS_DRUM_COUNT_IN, 0) ||
            !gp100_settings_set_i16(&settings, GP100_SETTINGS_LOOPER_SYNC, 0)) {
            return 40;
        }
        gp100_settings_update_crc(&settings);
        drum_enabled = false;
        menu.open = false;
        menu.selected = 0u;
        next_mode = GP100_UI_MODE_LOOPER;
        event.code = gp100_button_event_code(GP100_BUTTON_EDIT, GP100_BUTTON_PRESS);
        if (gp100_looper_screen_handle_event(&fresh, &settings, &preset_index, &drum_enabled, &menu, &event,
                                             &pair_release_guard, &clear_feedback, &next_mode) !=
                GP100_LOOPER_EVENT_UNHANDLED || menu.open) {
            return 41;
        }
        event.code = gp100_button_event_code(GP100_BUTTON_EDIT, GP100_BUTTON_RELEASE);
        if (gp100_looper_screen_handle_event(&fresh, &settings, &preset_index, &drum_enabled, &menu, &event,
                                             &pair_release_guard, &clear_feedback, &next_mode) !=
                GP100_LOOPER_EVENT_MENU_CHANGED || !menu.open || next_mode != GP100_UI_MODE_LOOPER) {
            return 42;
        }
        event.code = gp100_button_event_code(GP100_BUTTON_EXIT, GP100_BUTTON_PRESS);
        if (gp100_looper_screen_handle_event(&fresh, &settings, &preset_index, &drum_enabled, &menu, &event,
                                             &pair_release_guard, &clear_feedback, &next_mode) !=
                GP100_LOOPER_EVENT_UNHANDLED || !menu.open || next_mode != GP100_UI_MODE_LOOPER) {
            return 43;
        }
        /* After rec: PARA press stores Overdub. */
        menu.selected = GP100_LOOP_DRUMS_ROW_AFTER_REC;
        event.code = gp100_button_event_code(GP100_BUTTON_PARA, GP100_BUTTON_RELEASE);
        if (gp100_looper_screen_handle_event(&fresh, &settings, &preset_index, &drum_enabled, &menu, &event,
                                             &pair_release_guard, &clear_feedback, &next_mode) !=
                GP100_LOOPER_EVENT_SETTINGS_CHANGED ||
            !gp100_settings_get_i16(&settings, GP100_SETTINGS_LOOPER_DUB_AFTER_REC, &value) ||
            value != 1 || !gp100_settings_validate(&settings)) {
            return 44;
        }
        /* Sync: steps the engine grid too; it is saved. */
        event.code = gp100_encoder_event_code(GP100_ENCODER_PARA, true, 1u);
        if (gp100_looper_screen_handle_event(&fresh, &settings, &preset_index, &drum_enabled, &menu, &event,
                                             &pair_release_guard, &clear_feedback, &next_mode) !=
                GP100_LOOPER_EVENT_MENU_CHANGED || menu.selected != GP100_LOOP_DRUMS_ROW_SYNC ||
            preset_index != 0u) {
            return 45;
        }
        event.code = gp100_button_event_code(GP100_BUTTON_PARA, GP100_BUTTON_RELEASE);
        if (gp100_looper_screen_handle_event(&fresh, &settings, &preset_index, &drum_enabled, &menu, &event,
                                             &pair_release_guard, &clear_feedback, &next_mode) !=
                GP100_LOOPER_EVENT_SETTINGS_CHANGED || fresh.sync_grid != 1u ||
            !gp100_settings_get_i16(&settings, GP100_SETTINGS_LOOPER_SYNC, &value) || value != 1) {
            return 46;
        }
        fresh.sync_grid = 0u;
        gp100_looper_screen_apply_settings(&fresh, &settings);
        if (fresh.sync_grid != 1u) {
            return 47;
        }
        /* A quick knob steps the value both ways and stops at the ends (like the Tuner menu). */
        event.code = gp100_encoder_event_code(GP100_ENCODER_QUICK_2, false, 1u);
        for (int turn = 0; turn < 2; ++turn) {
            if (gp100_looper_screen_handle_event(&fresh, &settings, &preset_index, &drum_enabled, &menu,
                                                 &event, &pair_release_guard, &clear_feedback, &next_mode) !=
                    GP100_LOOPER_EVENT_SETTINGS_CHANGED || fresh.sync_grid != 0u ||
                fresh.position != GP100_LOOPER_POST_EFFECTS) {
                return 55;
            }
        }
        event.code = gp100_encoder_event_code(GP100_ENCODER_QUICK_1, true, 1u);
        if (gp100_looper_screen_handle_event(&fresh, &settings, &preset_index, &drum_enabled, &menu,
                                             &event, &pair_release_guard, &clear_feedback, &next_mode) !=
                GP100_LOOPER_EVENT_SETTINGS_CHANGED || fresh.sync_grid != 1u ||
            !gp100_settings_validate(&settings)) {
            return 56;
        }
        /* Row 3 (Drum bar) cycles Auto, Show, Hide; the menu renders on every row. */
        gp100_loop_drums_menu_view_from_settings(&menu_snapshot.menu, &menu, &settings, 120u, false);
        menu_snapshot.menu.open = true;
        menu_snapshot.tempo_bpm = 120u;
        for (uint8_t row = 0u; row < GP100_LOOP_DRUMS_ROWS; ++row) {
            menu_snapshot.menu.selected = row;
            menu_snapshot.drum_bar = row % 3u;
            if (!gp100_looper_screen_render(&canvas, &menu_snapshot, &theme)) {
                return 48;
            }
        }
        /* The footswitches keep working with the menu open: After rec Overdub goes on into overdub. */
        fresh.sync_grid = 0u;
        event.code = gp100_button_event_code(GP100_BUTTON_FOOTSWITCH_MINUS, GP100_BUTTON_PRESS);
        if (gp100_looper_screen_handle_event(&fresh, &settings, &preset_index, &drum_enabled, &menu, &event,
                                             &pair_release_guard, &clear_feedback, &next_mode) !=
                GP100_LOOPER_EVENT_ENGINE_ACTION || fresh.state != GP100_LOOPER_RECORDING) {
            return 49;
        }
        fresh.recorded_samples = 400u;
        if (gp100_looper_screen_handle_event(&fresh, &settings, &preset_index, &drum_enabled, &menu, &event,
                                             &pair_release_guard, &clear_feedback, &next_mode) !=
                GP100_LOOPER_EVENT_ENGINE_ACTION || fresh.state != GP100_LOOPER_PLAYING ||
            !fresh.dub_at_end || !menu.open) {
            return 50;
        }
        /* The audio callback starts the overdub once the take's ending fade has run. */
        for (unsigned block = 0u; block < 32u && fresh.state == GP100_LOOPER_PLAYING; ++block) {
            int32_t audio[GP100_LOOPER_FACTORY_BLOCK_FRAMES * 2u] = {0};
            gp100_looper_process_result_t processed;

            if (!gp100_looper_process_factory_block(&fresh, audio, &processed)) {
                return 53;
            }
        }
        if (fresh.state != GP100_LOOPER_OVERDUBBING || fresh.dub_at_end) {
            return 54;
        }
        /* The next press ends the overdub as usual. */
        if (gp100_looper_screen_handle_event(&fresh, &settings, &preset_index, &drum_enabled, &menu, &event,
                                             &pair_release_guard, &clear_feedback, &next_mode) !=
                GP100_LOOPER_EVENT_ENGINE_ACTION || fresh.state != GP100_LOOPER_PLAYING) {
            return 51;
        }
        /* Last row (Edit tone) opens the signal chain and closes the menu. */
        menu.selected = GP100_LOOP_DRUMS_ROW_EDIT_TONE;
        event.code = gp100_button_event_code(GP100_BUTTON_PARA, GP100_BUTTON_RELEASE);
        if (gp100_looper_screen_handle_event(&fresh, &settings, &preset_index, &drum_enabled, &menu, &event,
                                             &pair_release_guard, &clear_feedback, &next_mode) !=
                GP100_LOOPER_EVENT_MODE_CHANGED || next_mode != GP100_UI_MODE_EDIT || menu.open) {
            return 52;
        }
    }
    return 0;
}
