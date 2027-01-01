#include "looper_screen.h"

#include "play_screen.h"
#include "ui/render/ui_kit.h"
#include "ui/ui_palette.h"

#include "protocol/midi/midi_cc.h"
#include "protocol/midi/midi_message.h"
#include "storage/preset_record.h"

#include <stddef.h>
#include <string.h>

enum { kPanelMaxLevel = 99 };

static bool engine_is_valid(const gp100_looper_engine_t *engine)
{
    return engine != NULL && engine->sample_rate_hz != 0u &&
           engine->record_level <= GP100_LOOPER_MAX_LEVEL &&
           engine->playback_level <= GP100_LOOPER_MAX_LEVEL &&
           (engine->position == GP100_LOOPER_PRE_EFFECTS ||
            engine->position == GP100_LOOPER_POST_EFFECTS) &&
           (uint32_t)engine->state <=
               (uint32_t)GP100_LOOPER_STOPPED;
}

bool gp100_looper_screen_default_theme(
    gp100_looper_screen_theme_t *theme,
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
    theme->panel_rgb565 = GP100_UI_PANEL;
    theme->control_rgb565 = GP100_UI_CONTROL;
    theme->accent_rgb565 = GP100_UI_ACCENT;
    theme->record_rgb565 = GP100_UI_DANGER;
    theme->play_rgb565 = GP100_UI_PLAYBACK;
    theme->track_rgb565 = GP100_UI_TRACK;
    return true;
}

const char *gp100_looper_screen_status(
    const gp100_looper_screen_snapshot_t *snapshot)
{
    if (snapshot == NULL || !engine_is_valid(snapshot->engine)) {
        return NULL;
    }
    if (snapshot->clear_feedback) {
        return "Clean";
    }
    if (snapshot->engine->count_in_wait) {
        return "Count-in";
    }
    switch (snapshot->engine->state) {
    case GP100_LOOPER_RECORDING:
    case GP100_LOOPER_OVERDUBBING:
        return "Recording";
    case GP100_LOOPER_PLAYING:
        return "Playing";
    case GP100_LOOPER_STOPPED:
        return "Stop";
    case GP100_LOOPER_IDLE:
        return snapshot->engine->recorded_samples == 0u ? "Empty" : "Stop";
    default:
        return NULL;
    }
}

static uint8_t adjust_level(uint8_t value,
                            bool increase,
                            uint16_t detent_count)
{
    unsigned adjusted;

    if (increase) {
        adjusted = (unsigned)value + detent_count;
        return (uint8_t)(adjusted > kPanelMaxLevel
                             ? kPanelMaxLevel
                             : adjusted);
    }
    return detent_count > value ? 0u : (uint8_t)(value - detent_count);
}

static bool store_looper_setting(
    gp100_settings_record_t *settings,
    gp100_settings_field_t field,
    uint16_t value)
{
    if (!gp100_settings_set_i16(settings, field, (int16_t)value)) {
        return false;
    }
    gp100_settings_update_crc(settings);
    return true;
}

bool gp100_looper_screen_adjust(
    gp100_looper_engine_t *engine,
    gp100_settings_record_t *settings,
    uint16_t *logical_preset_index,
    gp100_looper_screen_control_t control,
    bool increase,
    uint16_t detent_count)
{
    uint8_t record_level;
    uint8_t playback_level;

    if (engine == NULL || settings == NULL ||
        logical_preset_index == NULL ||
        *logical_preset_index >= GP100_MIDI_PRESET_COUNT ||
        (unsigned)control >
            (unsigned)GP100_LOOPER_SCREEN_PRESET) {
        return false;
    }
    record_level = engine->record_level_target;
    playback_level = engine->playback_level_target;
    switch (control) {
    case GP100_LOOPER_SCREEN_RECORD_LEVEL:
        record_level = adjust_level(
            record_level, increase, detent_count);
        return gp100_looper_set_levels(
                   engine, record_level, playback_level) &&
               store_looper_setting(
                   settings, GP100_SETTINGS_LOOP_RECORD_VOLUME,
                   record_level);
    case GP100_LOOPER_SCREEN_POSITION: {
        gp100_looper_position_t position = increase
            ? GP100_LOOPER_PRE_EFFECTS
            : GP100_LOOPER_POST_EFFECTS;

        return gp100_looper_set_position(engine, position) &&
               store_looper_setting(
                   settings, GP100_SETTINGS_LOOPER_POSITION,
                   (uint16_t)position);
    }
    case GP100_LOOPER_SCREEN_PLAYBACK_LEVEL:
        playback_level = adjust_level(
            playback_level, increase, detent_count);
        return gp100_looper_set_levels(
                   engine, record_level, playback_level) &&
               store_looper_setting(
                   settings, GP100_SETTINGS_LOOP_PLAYBACK_VOLUME,
                   playback_level);
    case GP100_LOOPER_SCREEN_PRESET:
        /* Round and round, like PARA on Play. */
        *logical_preset_index = (uint16_t)((*logical_preset_index +
            (increase ? 1u : GP100_USER_PRESETS - 1u)) % GP100_USER_PRESETS);
        return true;
    default:
        return false;
    }
}

static bool stop_from_any_active_state(
    gp100_looper_engine_t *engine,
    bool *changed)
{
    bool first_changed = false;
    bool second_changed = false;

    if (engine->state == GP100_LOOPER_RECORDING ||
        engine->state == GP100_LOOPER_OVERDUBBING) {
        if (!gp100_looper_handle_event(
                engine, GP100_LOOPER_PLAY, &first_changed)) {
            return false;
        }
    }
    if (engine->end_samples != 0u) {
        engine->stop_at_end = true;
    }
    if (engine->state == GP100_LOOPER_PLAYING &&
        !gp100_looper_handle_event(
            engine, GP100_LOOPER_STOP, &second_changed)) {
        return false;
    }
    if (changed != NULL) {
        *changed = first_changed || second_changed;
    }
    return true;
}

bool gp100_looper_screen_handle_footswitch(
    gp100_looper_engine_t *engine,
    gp100_looper_footswitch_t footswitch,
    bool long_press,
    bool *changed,
    bool *clear_feedback)
{
    gp100_looper_event_t event;
    bool local_changed = false;

    if (engine == NULL ||
        (unsigned)footswitch >
            (unsigned)GP100_LOOPER_FOOTSWITCH_STOP_CLEAR) {
        return false;
    }
    if (clear_feedback != NULL) {
        *clear_feedback = false;
    }
    if (footswitch == GP100_LOOPER_FOOTSWITCH_STOP_CLEAR) {
        if (!long_press) {
            return stop_from_any_active_state(engine, changed);
        }
        if (!gp100_looper_handle_event(
                engine, GP100_LOOPER_CLEAR, &local_changed)) {
            return false;
        }
        if (clear_feedback != NULL) {
            *clear_feedback = local_changed;
        }
    } else {
        if (long_press) {
            return false;
        }
        event = (engine->state == GP100_LOOPER_IDLE ||
                 engine->state == GP100_LOOPER_PLAYING)
            ? GP100_LOOPER_RECORD_OR_OVERDUB
            : GP100_LOOPER_PLAY;
        if (!gp100_looper_handle_event(
                engine, event, &local_changed)) {
            return false;
        }
    }
    if (changed != NULL) {
        *changed = local_changed;
    }
    return true;
}

static int16_t setting_or_zero(const gp100_settings_record_t *settings,
                               gp100_settings_field_t field)
{
    int16_t value = 0;

    return gp100_settings_get_i16(settings, field, &value) ? value : 0;
}

void gp100_looper_screen_apply_settings(
    gp100_looper_engine_t *engine,
    const gp100_settings_record_t *settings)
{
    if (engine == NULL || settings == NULL) {
        return;
    }
    const int16_t sync = setting_or_zero(settings, GP100_SETTINGS_LOOPER_SYNC);
    engine->sync_grid = sync >= 0 && sync <= 3 ? (uint8_t)sync : 0u;
}

bool gp100_looper_drums_in(const gp100_settings_record_t *settings)
{
    return setting_or_zero(settings, GP100_SETTINGS_LOOPER_DRUMS_OUT) != 1;
}

bool gp100_looper_screen_follow_drums(const gp100_looper_engine_t *engine,
                                      const gp100_settings_record_t *settings,
                                      uint8_t *last_state,
                                      bool *drum_enabled)
{
    if (engine == NULL || settings == NULL || last_state == NULL || drum_enabled == NULL) {
        return false;
    }
    const gp100_looper_state_t state = engine->state;
    const uint8_t seen = *last_state;

    *last_state = (uint8_t)(state + 1);
    if (seen == 0u || seen == (uint8_t)(state + 1)) {
        return false;
    }
    const gp100_looper_state_t before = (gp100_looper_state_t)(seen - 1u);
    const bool was_running = before == GP100_LOOPER_RECORDING || before == GP100_LOOPER_PLAYING ||
                             before == GP100_LOOPER_OVERDUBBING;
    bool want = *drum_enabled;

    if (before == GP100_LOOPER_IDLE && state == GP100_LOOPER_RECORDING) {
        want = gp100_looper_drums_in(settings);          /* a new take */
    } else if (was_running && (state == GP100_LOOPER_STOPPED || state == GP100_LOOPER_IDLE)) {
        want = false;                                    /* STOP, CLEAR, a cancelled count-in */
    } else if (before == GP100_LOOPER_STOPPED && state == GP100_LOOPER_PLAYING) {
        want = gp100_looper_drums_in(settings);          /* PLAY: together from beat 1 */
    }
    if (want == *drum_enabled) {
        return false;
    }
    *drum_enabled = want;
    return true;
}

bool gp100_looper_screen_hold_undoes(const gp100_looper_engine_t *engine)
{
    return engine != NULL && engine->undo_ready &&
           (engine->state == GP100_LOOPER_PLAYING || engine->state == GP100_LOOPER_OVERDUBBING);
}

/* An overdub that still runs ends first; the loop plays on without it. */
static bool undo_with_footswitch(gp100_looper_engine_t *engine)
{
    if (engine->state == GP100_LOOPER_OVERDUBBING &&
        !gp100_looper_handle_event(engine, GP100_LOOPER_PLAY, NULL)) {
        return false;
    }
    return gp100_looper_undo(engine);
}

bool gp100_looper_screen_press(gp100_looper_engine_t *engine, const gp100_settings_record_t *settings,
                               gp100_looper_button_t button, bool *clear_feedback)
{
    bool changed;

    if (engine == NULL || settings == NULL || (unsigned)button > GP100_LOOPER_BUTTON_UNDO) {
        return false;
    }
    if (button == GP100_LOOPER_BUTTON_UNDO) {
        return gp100_looper_undo(engine);
    }
    if (button != GP100_LOOPER_BUTTON_RECORD_PLAY) {
        return gp100_looper_screen_handle_footswitch(engine, GP100_LOOPER_FOOTSWITCH_STOP_CLEAR,
                                                     button == GP100_LOOPER_BUTTON_CLEAR, &changed, clear_feedback);
    }
    const bool starts_new = engine->state == GP100_LOOPER_IDLE &&
                            engine->recorded_samples == 0u && !engine->count_in_wait;
    const bool ends_first_take = engine->state == GP100_LOOPER_RECORDING &&
                                 !engine->count_in_wait &&
                                 setting_or_zero(settings, GP100_SETTINGS_LOOPER_DUB_AFTER_REC) == 1;
    if (!gp100_looper_screen_handle_footswitch(engine, GP100_LOOPER_FOOTSWITCH_RECORD_PLAY,
                                               false, &changed, clear_feedback)) {
        return false;
    }
    /* After rec: Overdub. The audio callback starts the overdub when the take has ended
     * (a synced take ends on the grid) and its fade has run; see dub_at_end. */
    if (ends_first_take && (engine->state == GP100_LOOPER_PLAYING ||
                            engine->state == GP100_LOOPER_RECORDING)) {
        engine->dub_at_end = true;
    }
    /* A new take waits for the count-in, or for the drums to start from the top
     * (the audio callback ends the wait; the drums follow, see follow_drums). */
    if (starts_new && engine->state == GP100_LOOPER_RECORDING &&
        (gp100_looper_drums_in(settings) ||
         setting_or_zero(settings, GP100_SETTINGS_DRUM_COUNT_IN) == 1)) {
        engine->count_in_wait = true;
    }
    return true;
}

/* Both footswitches leave the Looper, but the first of them has already done what it does alone: take that back. A take or
 * an overdub that it ended stays ended (the loop plays), and a count-in that it called off stays off. */
static bool take_back_press(gp100_looper_engine_t *engine, bool *drum_enabled)
{
    const gp100_looper_state_t before = engine->press_state, now = engine->state;
    bool done = false;

    if (!engine->press_known) {
        return false;
    }
    engine->press_known = false;
    engine->dub_at_end = false;             /* After rec: Overdub, not when leaving */
    if (before == GP100_LOOPER_IDLE && now == GP100_LOOPER_RECORDING) {
        done = gp100_looper_handle_event(engine, GP100_LOOPER_CLEAR, NULL);
    } else if (before != GP100_LOOPER_OVERDUBBING && now == GP100_LOOPER_OVERDUBBING) {
        done = gp100_looper_drop_overdub(engine);
    } else if (before == GP100_LOOPER_STOPPED && now == GP100_LOOPER_PLAYING) {
        done = gp100_looper_handle_event(engine, GP100_LOOPER_STOP, NULL);
    } else if ((before == GP100_LOOPER_PLAYING || before == GP100_LOOPER_OVERDUBBING) && now == GP100_LOOPER_STOPPED) {
        done = gp100_looper_handle_event(engine, GP100_LOOPER_PLAY, NULL);
    }
    if (done) {
        *drum_enabled = engine->press_drums;
    }
    return done;
}

bool gp100_looper_screen_take_settings(gp100_looper_engine_t *engine, const gp100_settings_record_t *before,
                                       const gp100_settings_record_t *settings, bool *drum_enabled)
{
    const int16_t record = setting_or_zero(settings, GP100_SETTINGS_LOOP_RECORD_VOLUME);
    const int16_t play = setting_or_zero(settings, GP100_SETTINGS_LOOP_PLAYBACK_VOLUME);
    const int16_t position = setting_or_zero(settings, GP100_SETTINGS_LOOPER_POSITION);
    const bool in = gp100_looper_drums_in(settings);
    const bool running = engine->state == GP100_LOOPER_RECORDING ||
                         engine->state == GP100_LOOPER_PLAYING ||
                         engine->state == GP100_LOOPER_OVERDUBBING;

    gp100_looper_screen_apply_settings(engine, settings);
    if (in != gp100_looper_drums_in(before) && (!in || running)) {
        *drum_enabled = in;
    }
    if ((record != setting_or_zero(before, GP100_SETTINGS_LOOP_RECORD_VOLUME) ||
         play != setting_or_zero(before, GP100_SETTINGS_LOOP_PLAYBACK_VOLUME)) &&
        !gp100_looper_set_levels(engine, (uint8_t)record, (uint8_t)play)) {
        return false;
    }
    /* Another position clears the loop: only when it is this setting that changed. */
    return position == setting_or_zero(before, GP100_SETTINGS_LOOPER_POSITION) ||
           gp100_looper_set_position(engine, position == 1 ? GP100_LOOPER_PRE_EFFECTS : GP100_LOOPER_POST_EFFECTS);
}

gp100_looper_event_result_t gp100_looper_screen_handle_event(
    gp100_looper_engine_t *engine,
    gp100_settings_record_t *settings,
    uint16_t *logical_preset_index,
    bool *drum_enabled,
    gp100_loop_drums_menu_t *menu,
    const gp100_event_t *event,
    bool *pair_release_guard,
    bool *clear_feedback,
    gp100_ui_mode_t *next_mode)
{
    gp100_ui_control_event_t decoded;
    gp100_ui_mode_t target;

    if (engine == NULL || settings == NULL || logical_preset_index == NULL ||
        drum_enabled == NULL || menu == NULL || event == NULL || pair_release_guard == NULL ||
        clear_feedback == NULL || next_mode == NULL ||
        !gp100_decode_ui_control_event(event, &decoded)) {
        return GP100_LOOPER_EVENT_INVALID;
    }
    *clear_feedback = false;
    if (menu->open) {
        /* LOOP + DRUMS menu; the footswitches and the other buttons keep working. */
        switch (gp100_loop_drums_menu_handle(menu, settings, &decoded)) {
        case GP100_LOOP_DRUMS_MENU_INVALID: return GP100_LOOPER_EVENT_INVALID;
        case GP100_LOOP_DRUMS_MENU_SWALLOWED: return GP100_LOOPER_EVENT_UNHANDLED;
        case GP100_LOOP_DRUMS_MENU_VIEW: return GP100_LOOPER_EVENT_MENU_CHANGED;
        case GP100_LOOP_DRUMS_MENU_SETTINGS:
            gp100_looper_screen_apply_settings(engine, settings);
            return GP100_LOOPER_EVENT_SETTINGS_CHANGED;
        case GP100_LOOP_DRUMS_MENU_EDIT_TONE:
            *next_mode = GP100_UI_MODE_EDIT;
            return GP100_LOOPER_EVENT_MODE_CHANGED;
        default: break;
        }
    }
    if (decoded.kind != GP100_UI_CONTROL_TICK) {
        engine->mode_refused = false;
    }
    if (decoded.kind == GP100_UI_CONTROL_ENCODER) {
        gp100_looper_screen_control_t control =
            (gp100_looper_screen_control_t)decoded.control;

        /* Another Mode erases the loop: too much for a knob that a foot or a sleeve can touch. */
        if (control == GP100_LOOPER_SCREEN_POSITION &&
            (engine->state != GP100_LOOPER_IDLE || engine->recorded_samples != 0u)) {
            engine->mode_refused = (decoded.action == GP100_BUTTON_PRESS) != (engine->position == GP100_LOOPER_PRE_EFFECTS);
            return engine->mode_refused ? GP100_LOOPER_EVENT_MENU_CHANGED : GP100_LOOPER_EVENT_UNHANDLED;
        }

        if (decoded.control > GP100_ENCODER_PARA ||
            !gp100_looper_screen_adjust(
                engine, settings, logical_preset_index, control,
                decoded.action == GP100_BUTTON_PRESS,
                decoded.amount)) {
            return GP100_LOOPER_EVENT_INVALID;
        }
        return control == GP100_LOOPER_SCREEN_PRESET
            ? GP100_LOOPER_EVENT_PRESET_SELECTED
            : GP100_LOOPER_EVENT_SETTINGS_CHANGED;
    }
    if (decoded.kind == GP100_UI_CONTROL_FOOTSWITCH_PAIR) {
        engine->stop_on_release = false;    /* + came down first: both together leave, they do not stop */
        engine->stop_held = false;
        if (decoded.action == GP100_BUTTON_PRESS && take_back_press(engine, drum_enabled)) {
            return GP100_LOOPER_EVENT_TAKEN_BACK;
        }
        if (decoded.action != GP100_BUTTON_RELEASE) {
            return GP100_LOOPER_EVENT_UNHANDLED;
        }
        if (*pair_release_guard) {
            *pair_release_guard = false;
            return GP100_LOOPER_EVENT_PAIR_RELEASE_GUARDED;
        }
        menu->open = false;
        *next_mode = GP100_UI_MODE_PLAY;
        return GP100_LOOPER_EVENT_MODE_CHANGED;
    }
    if (decoded.kind != GP100_UI_CONTROL_BUTTON) {
        return GP100_LOOPER_EVENT_UNHANDLED;
    }
    if (decoded.control == GP100_BUTTON_PARA &&
        decoded.action == GP100_BUTTON_RELEASE) {
        /* Quick way to step Sync (also in the menu); it is saved. */
        if (!gp100_loop_drums_menu_step(settings, GP100_LOOP_DRUMS_ROW_SYNC, 1, true)) {
            return GP100_LOOPER_EVENT_INVALID;
        }
        gp100_looper_screen_apply_settings(engine, settings);
        return GP100_LOOPER_EVENT_SETTINGS_CHANGED;
    }
    /* A second tap within 0.4 s comes as DOUBLE_PRESS: for the looper it is just a press. */
    if (decoded.action == GP100_BUTTON_DOUBLE_PRESS &&
        (decoded.control == GP100_BUTTON_FOOTSWITCH_MINUS ||
         decoded.control == GP100_BUTTON_FOOTSWITCH_PLUS)) {
        decoded.action = GP100_BUTTON_PRESS;
    }
    if (decoded.control == GP100_BUTTON_FOOTSWITCH_MINUS || decoded.control == GP100_BUTTON_FOOTSWITCH_PLUS) {
        engine->press_known = decoded.action == GP100_BUTTON_PRESS;
        engine->press_state = engine->state;
        engine->press_drums = *drum_enabled;
        if (engine->press_known) *pair_release_guard = false;   /* a new press: the one that opened the Looper is over */
    }
    if (decoded.control == GP100_BUTTON_FOOTSWITCH_MINUS &&
        decoded.action == GP100_BUTTON_PRESS) {
        if (!gp100_looper_screen_press(engine, settings, GP100_LOOPER_BUTTON_RECORD_PLAY, clear_feedback)) {
            return GP100_LOOPER_EVENT_INVALID;
        }
        return GP100_LOOPER_EVENT_ENGINE_ACTION;
    }
    if (decoded.control == GP100_BUTTON_FOOTSWITCH_PLUS) {
        /* With an overdub to take back, a tap stops only when + comes up again: holding undoes or redoes. */
        const bool pending = engine->stop_on_release;
        engine->stop_on_release = false;
        if (decoded.action == GP100_BUTTON_RELEASE && engine->stop_held) {
            engine->stop_held = false;
            return GP100_LOOPER_EVENT_MENU_CHANGED;
        }
        if (decoded.action == GP100_BUTTON_PRESS && gp100_looper_screen_hold_undoes(engine)) {
            engine->stop_on_release = true;
            return GP100_LOOPER_EVENT_UNHANDLED;
        }
        /* Holding clears only a loop that had stopped before + went down. */
        if (decoded.action == GP100_BUTTON_PRESS) {
            engine->hold_clears = engine->state == GP100_LOOPER_IDLE || engine->state == GP100_LOOPER_STOPPED;
            engine->stop_held = !engine->hold_clears;
        }
        if (!pending && decoded.action == GP100_BUTTON_HOLD && !engine->hold_clears) {
            return GP100_LOOPER_EVENT_UNHANDLED;
        }
        if (pending && decoded.action == GP100_BUTTON_HOLD) {
            if (!gp100_looper_screen_hold_undoes(engine)) {
                return GP100_LOOPER_EVENT_UNHANDLED;
            }
            return undo_with_footswitch(engine) ? GP100_LOOPER_EVENT_ENGINE_ACTION : GP100_LOOPER_EVENT_INVALID;
        }
        if (pending && decoded.action == GP100_BUTTON_RELEASE) {
            return gp100_looper_screen_press(engine, settings, GP100_LOOPER_BUTTON_STOP, clear_feedback)
                ? GP100_LOOPER_EVENT_ENGINE_ACTION : GP100_LOOPER_EVENT_INVALID;
        }
    }
    if (decoded.control == GP100_BUTTON_FOOTSWITCH_PLUS &&
        (decoded.action == GP100_BUTTON_PRESS ||
         decoded.action == GP100_BUTTON_HOLD)) {
        if (!gp100_looper_screen_press(
                engine, settings,
                decoded.action == GP100_BUTTON_HOLD ? GP100_LOOPER_BUTTON_CLEAR : GP100_LOOPER_BUTTON_STOP,
                clear_feedback)) {
            return GP100_LOOPER_EVENT_INVALID;
        }
        return GP100_LOOPER_EVENT_ENGINE_ACTION;
    }
    if (decoded.control == GP100_BUTTON_DRUM) {
        if (decoded.action == GP100_BUTTON_RELEASE) {
            /* DRUM puts the drums in or out of the loop (saved). They sound when the loop
             * runs: out = silent now; in = back at the loop start, or with REC / PLAY. */
            const bool in = !gp100_looper_drums_in(settings);
            const bool running = engine->state == GP100_LOOPER_RECORDING ||
                                 engine->state == GP100_LOOPER_PLAYING ||
                                 engine->state == GP100_LOOPER_OVERDUBBING;

            if (!store_looper_setting(settings, GP100_SETTINGS_LOOPER_DRUMS_OUT, in ? 0u : 1u)) {
                return GP100_LOOPER_EVENT_INVALID;
            }
            if (!in || running) {
                *drum_enabled = in;
            }
            return GP100_LOOPER_EVENT_DRUM_TOGGLED;
        }
        if (decoded.action == GP100_BUTTON_HOLD) {
            *next_mode = GP100_UI_MODE_DRUM;
            return GP100_LOOPER_EVENT_MODE_CHANGED;
        }
        return GP100_LOOPER_EVENT_UNHANDLED;
    }
    if (decoded.control == GP100_BUTTON_SAVE &&
        decoded.action == GP100_BUTTON_RELEASE) {
        target = GP100_UI_MODE_SAVE;
    } else if (decoded.control == GP100_BUTTON_GLOBAL &&
               decoded.action == GP100_BUTTON_RELEASE) {   /* not on press: a hold opens the guide */
        target = GP100_UI_MODE_GLOBAL;
    } else if (decoded.control == GP100_BUTTON_EXIT) {
        target = GP100_UI_MODE_PLAY;
    } else if (decoded.control == GP100_BUTTON_EDIT) {
        if (decoded.action != GP100_BUTTON_RELEASE) {
            return GP100_LOOPER_EVENT_UNHANDLED;
        }
        menu->open = true;
        return GP100_LOOPER_EVENT_MENU_CHANGED;
    } else {
        return GP100_LOOPER_EVENT_UNHANDLED;
    }
    engine->stop_held = false;
    menu->open = false;
    *next_mode = target;
    return GP100_LOOPER_EVENT_MODE_CHANGED;
}

static void format_unsigned(char *buffer, size_t capacity, uint32_t value)
{
    char reversed[10];
    size_t count = 0u;
    size_t output = 0u;

    do {
        reversed[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value != 0u && count < sizeof(reversed));
    while (count != 0u && output + 1u < capacity) {
        buffer[output++] = reversed[--count];
    }
    buffer[output] = '\0';
}

static size_t frame_count(const gp100_looper_engine_t *engine,
                          size_t samples)
{
    return engine->position == GP100_LOOPER_POST_EFFECTS
               ? samples / 2u
               : samples;
}

/* "12.3" (tenths, rounded); at most 999.9. */
static size_t format_tenths(char *out, size_t frames, uint32_t rate)
{
    uint32_t tenths = (uint32_t)(((uint64_t)frames * 10u + rate / 2u) / rate);
    char digits[8];
    size_t n = 0u;
    size_t length = 0u;

    if (tenths > 9999u) {
        tenths = 9999u;
    }
    do {
        digits[n++] = (char)('0' + tenths % 10u);
        tenths /= 10u;
    } while (tenths != 0u || n < 2u);
    while (n > 1u) {
        out[length++] = digits[--n];
    }
    out[length++] = '.';
    out[length++] = digits[0];
    out[length] = '\0';
    return length;
}

/* Recording: "2.6/45s" (so far / the most this Mode can hold).
 * A loop: "1.2/3.7s" (position / length). Count-in: "2/4" (beat / beats in the bar). */
static void format_time(char *out, const gp100_looper_engine_t *engine)
{
    const uint32_t rate = engine->sample_rate_hz;
    const size_t recorded = frame_count(engine, engine->recorded_samples);
    size_t length;

    if (engine->count_in_wait) {
        out[0] = (char)('0' + (engine->count_in_beat != 0u ? engine->count_in_beat : 1u));
        out[1] = '/';
        out[2] = (char)('0' + (engine->count_in_beats >= 2u && engine->count_in_beats <= 9u
                               ? engine->count_in_beats : 4u));
        out[3] = '\0';
        return;
    }
    if (engine->state == GP100_LOOPER_RECORDING || recorded == 0u) {
        const uint32_t max_seconds =
            (uint32_t)(frame_count(engine, engine->storage_capacity_samples) / rate);
        char number[4];

        length = format_tenths(out, engine->state == GP100_LOOPER_RECORDING ? recorded : 0u, rate);
        out[length++] = '/';
        format_unsigned(number, sizeof(number), max_seconds);
        for (size_t i = 0u; number[i] != '\0'; ++i) {
            out[length++] = number[i];
        }
    } else {
        length = format_tenths(out, frame_count(engine, engine->playback_position), rate);
        out[length++] = '/';
        length += format_tenths(out + length, recorded, rate);
    }
    out[length++] = 's';
    out[length] = '\0';
}

/* Where the loop is, 0 to 1; while recording: how full the memory is. */
static float loop_part(const gp100_looper_engine_t *engine)
{
    const bool recording = engine->state == GP100_LOOPER_RECORDING;
    const size_t whole = recording ? engine->storage_capacity_samples : engine->recorded_samples;
    const size_t part = recording ? engine->recorded_samples : engine->playback_position;
    return whole == 0u || engine->count_in_wait ? 0.0f : part >= whole ? 1.0f : (float)part / (float)whole;
}

static uint16_t status_color(const gp100_looper_screen_snapshot_t *snapshot)
{
    const gp100_looper_engine_t *engine = snapshot->engine;
    if (engine->count_in_wait) return GP100_UI_MODE_DRUM_COLOR;
    if (snapshot->clear_feedback) return GP100_UI_MUTED;
    return engine->state == GP100_LOOPER_RECORDING || engine->state == GP100_LOOPER_OVERDUBBING ? GP100_UI_DANGER
         : engine->state == GP100_LOOPER_PLAYING ? GP100_UI_PLAYBACK : GP100_UI_MUTED;
}

/* A bar with round ends, filled from the left. */
static void draw_bar(const gp100_kit_t *k, int y, int height, float part, uint16_t color, uint16_t back)
{
    enum { kLeft = 4, kWidth = 152 };
    const float radius = (float)height / 2.0f, width = part * (float)kWidth;
    gp100_round_box(k->c, kLeft, (float)y, kWidth, (float)height, radius, 0.0f, back, 255u);
    if (part > 0.0f)
        gp100_round_box(k->c, kLeft, (float)y, width < (float)height ? (float)height : width, (float)height, radius, 0.0f, color, 255u);
}

/* One footswitch and what a press does now, like the cards on the Play screen. color 0 = nothing to light up. */
static void draw_card(const gp100_kit_t *k, bool plus, const char *action, bool hold, uint16_t color)
{
    const int left = plus ? 81 : 3;
    const uint16_t ink = gp100_kit_ink(k, color);
    gp100_round_box(k->c, (float)left, 60.0f, 76.0f, 22.0f, 6.0f, 0.0f, color != 0u ? gp100_mix(k->bg, ink, 60u) : k->panel, 255u);
    if (color != 0u) gp100_round_box(k->c, (float)left, 60.0f, 76.0f, 22.0f, 6.0f, 1.5f, ink, 255u);
    gp100_kit_footswitch(k, left + 11, 71, plus, color != 0u ? ink : k->muted);
    if (action == NULL) return;
    if (hold) (void)gp100_smooth_text(k->c, GP100_KIT_SMALL, left + 48, 68, action, 54, SMOOTH_CENTER, k->fg);
    else (void)gp100_kit_text(k, GP100_KIT_VALUE, left + 47, 67, action, 52, SMOOTH_CENTER, k->fg);
}

static void draw_cards(const gp100_kit_t *k, const gp100_looper_screen_snapshot_t *snapshot)
{
    const gp100_looper_engine_t *engine = snapshot->engine;
    const uint16_t red = GP100_UI_DANGER, blue = GP100_UI_PLAYBACK;
    if (engine->count_in_wait) {                    /* either footswitch calls the take off */
        draw_card(k, false, "CANCEL", false, GP100_UI_MODE_DRUM_COLOR);
        draw_card(k, true, "CANCEL", false, GP100_UI_MODE_DRUM_COLOR);
        return;
    }
    const bool dub_next = snapshot->menu.value[GP100_LOOP_DRUMS_ROW_AFTER_REC] == 1u;
    switch (engine->state) {
    case GP100_LOOPER_IDLE: draw_card(k, false, "REC", false, red); break;
    case GP100_LOOPER_RECORDING: draw_card(k, false, dub_next ? "DUB" : "PLAY", false, dub_next ? red : blue); break;
    case GP100_LOOPER_PLAYING: draw_card(k, false, "DUB", false, red); break;
    default: draw_card(k, false, "PLAY", false, blue); break;
    }
    if (gp100_looper_screen_hold_undoes(engine)) {   /* tap / hold, in two small lines */
        draw_card(k, true, NULL, false, GP100_UI_ACCENT);
        (void)gp100_smooth_text(k->c, GP100_KIT_SMALL, 127, 63, "STOP", 54, SMOOTH_CENTER, k->fg);
        (void)gp100_smooth_text(k->c, GP100_KIT_SMALL, 127, 73,
                                engine->undo_done != engine->undo_requested ? "Hold: redo" : "Hold: undo",
                                54, SMOOTH_CENTER, k->fg);
    }
    else if (engine->state == GP100_LOOPER_IDLE && engine->recorded_samples == 0u) draw_card(k, true, NULL, false, 0u);
    else if (!engine->stop_held && (engine->state == GP100_LOOPER_IDLE || engine->state == GP100_LOOPER_STOPPED))
        draw_card(k, true, "Hold: clear", true, 0u);
    else draw_card(k, true, "STOP", false, 0u);
}

/* The state in large letters, the time, the loop as a bar and the drums (or the beats of the count-in) as a thin one below it. */
static void draw_loop(const gp100_kit_t *k, const gp100_looper_screen_snapshot_t *snapshot, const char *status)
{
    const gp100_looper_engine_t *engine = snapshot->engine;
    const uint16_t color = gp100_kit_ink(k, status_color(snapshot)), drum = gp100_kit_ink(k, GP100_UI_MODE_DRUM_COLOR);
    const uint16_t dim = gp100_mix(k->bg, k->faint, 150u);
    const bool runs = engine->state == GP100_LOOPER_RECORDING || engine->state == GP100_LOOPER_OVERDUBBING ||
                      engine->state == GP100_LOOPER_PLAYING;
    char time[24];

    if (!engine->count_in_wait && engine->state == GP100_LOOPER_RECORDING) status = "Rec";
    else if (engine->state == GP100_LOOPER_OVERDUBBING) status = "Dub";
    if (runs) gp100_disc(k->c, 10.0f, 22.5f, 4.5f, color, 255u);
    const int width = gp100_kit_text(k, GP100_KIT_BIG, runs ? 19 : 4, 15, status, 90, SMOOTH_LEFT, runs ? color : k->fg);
    format_time(time, engine);
    (void)gp100_kit_text(k, GP100_KIT_MEDIUM, 156, 18, time, 156 - (runs ? 19 : 4) - width - 6, SMOOTH_RIGHT, k->fg);

    draw_bar(k, 34, 8, loop_part(engine), color, k->faint);
    for (int quarter = 1; quarter < 4; ++quarter) gp100_blend_rect(k->c, 4 + 38 * quarter, 34, 1, 8, k->bg, 200u);
    if (engine->count_in_beat != 0u) {
        const int beats = engine->count_in_beats >= 2u && engine->count_in_beats <= 9u ? engine->count_in_beats : 4;
        for (int beat = 0; beat < beats; ++beat)
            gp100_blend_rect(k->c, 4 + beat * 152 / beats, 44, 152 / beats - 3, 3, beat < engine->count_in_beat ? drum : dim, 255u);
    } else if (snapshot->drum_bar != GP100_LOOPER_DRUM_BAR_HIDE) {
        draw_bar(k, 44, 3, engine->drum_pattern_ticks != 0u
                               ? (float)engine->drum_pattern_position / (float)engine->drum_pattern_ticks : 0.0f, drum, dim);
    }
}

/* What the drums do while they are silent. */
static const char *drum_note(const gp100_looper_screen_snapshot_t *snapshot)
{
    const gp100_looper_engine_t *engine = snapshot->engine;
    if (engine->drum_waiting) return "Waiting";
    if (snapshot->drum_bar == GP100_LOOPER_DRUM_BAR_HIDE || engine->drum_pattern_ticks != 0u || engine->count_in_beat != 0u) return NULL;
    return !snapshot->drums_in ? "Drums off"
         : engine->state == GP100_LOOPER_IDLE || engine->state == GP100_LOOPER_STOPPED ? "Drums on" : NULL;
}

bool gp100_looper_screen_render(
    gp100_display_canvas_t *canvas,
    const gp100_looper_screen_snapshot_t *snapshot,
    const gp100_looper_screen_theme_t *theme)
{
    static const char *const sync[] = {"Sync off", "Sync 1/4", "Sync 1/8", "Sync 1/16"};
    char code[GP100_PRESET_CODE_SIZE];
    char text[16], record[8], playback[8];

    if (canvas == NULL || snapshot == NULL || theme == NULL ||
        !engine_is_valid(snapshot->engine) ||
        canvas->width < GP100_UI_LOGICAL_WIDTH ||
        canvas->height < GP100_UI_LOGICAL_HEIGHT ||
        !gp100_play_screen_patch_code(snapshot->logical_preset_index, code)) {
        return false;
    }
    const gp100_looper_engine_t *engine = snapshot->engine;
    const char *status = gp100_looper_screen_status(snapshot);
    if (status == NULL) {
        return false;
    }
    const gp100_kit_t k = gp100_kit_begin(canvas);
    draw_loop(&k, snapshot, status);
    gp100_kit_header(&k, code, snapshot->preset_name, false, NULL, 0u);
    if (snapshot->menu.open) {
        return gp100_loop_drums_menu_draw(canvas, &snapshot->menu, GP100_UI_MODE_LOOPER_COLOR);
    }

    /* PARA steps Sync. The tempo is the one of the drums, so that a wrong one shows before recording. */
    int tempo_width = 0;
    const int sync_width = gp100_smooth_text(canvas, GP100_KIT_SMALL, 4, 50, sync[engine->sync_grid & 3u], 54, SMOOTH_LEFT,
                            gp100_kit_ink(&k, GP100_UI_MODE_LOOPER_COLOR));
    if (snapshot->tempo_bpm != 0u) {
        const bool global = snapshot->tempo_from_patch && snapshot->tempo_global;
        text[0] = 'G';
        text[1] = ' ';
        const size_t length = gp100_kit_number(text + (global ? 2 : 0), snapshot->tempo_bpm);
        if (!global) memcpy(text + length, " BPM", 5u);
        tempo_width = gp100_smooth_text(canvas, GP100_KIT_SMALL, 156, 50, text, 56, SMOOTH_RIGHT,
                                gp100_kit_ink(&k, global ? GP100_UI_MODE_LOOPER_COLOR
                                                  : snapshot->tempo_from_patch ? GP100_UI_ACCENT : GP100_UI_MODE_DRUM_COLOR));
    }
    const char *note = engine->mode_refused ? "Clear first" : drum_note(snapshot);
    const int left = 4 + sync_width, right = 156 - tempo_width;
    if (note != NULL) (void)gp100_smooth_text(canvas, GP100_KIT_SMALL, (left + right) / 2, 50, note, right - left - 2, SMOOTH_CENTER,
                                             engine->mode_refused ? gp100_kit_ink(&k, GP100_UI_ACCENT) : k.muted);
    draw_cards(&k, snapshot);

    (void)gp100_kit_number(record, engine->record_level);
    (void)gp100_kit_number(playback, engine->playback_level);
    const gp100_kit_knob_t knobs[3] = {
        {GP100_KIT_DIAL, "Rec", record, (float)engine->record_level / (float)kPanelMaxLevel, 0u},
        {GP100_KIT_CHOICE, "Mode", engine->position == GP100_LOOPER_PRE_EFFECTS ? "PRE" : "POST", 0.0f, 0u},
        {GP100_KIT_DIAL, "Play", playback, (float)engine->playback_level / (float)kPanelMaxLevel, 0u}
    };
    gp100_kit_knobs(&k, knobs, GP100_UI_MODE_LOOPER_COLOR, GP100_KIT_KNOBS_LOW);
    return true;
}
