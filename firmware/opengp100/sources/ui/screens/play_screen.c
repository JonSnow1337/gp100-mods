#include "play_screen.h"

#include "audio/effects/effect_catalog.h"
#include "ui/render/effect_art.h"
#include "ui/render/ui_kit.h"
#include "ui/ui_palette.h"
#include "storage/patch_chain.h"

#include <stddef.h>
#include <string.h>

static const char *const family_labels[GP100_EFFECT_FAMILY_COUNT] = {
    "FX", "DST", "AMP", "NR", "CAB", "EQ", "MOD", "DLY", "REV"
};

static bool name_is_terminated(const char name[GP100_PRESET_NAME_SIZE + 1u])
{
    size_t index;

    for (index = 0u; index <= GP100_PRESET_NAME_SIZE; ++index) {
        if (name[index] == '\0') {
            return true;
        }
    }
    return false;
}

static bool snapshot_is_valid(
    const gp100_play_screen_snapshot_t *snapshot)
{
    size_t switch_index;
    size_t assignment;

    if (snapshot == NULL ||
        snapshot->logical_preset >= GP100_TOTAL_LOGICAL_PRESETS ||
        !name_is_terminated(snapshot->preset_name) ||
        (snapshot->footswitch_mode != GP100_FOOTSWITCH_MODE_PATCH &&
         snapshot->footswitch_mode != GP100_FOOTSWITCH_MODE_STOMP &&
         snapshot->footswitch_mode != GP100_FOOTSWITCH_MODE_MOMENTARY &&
         snapshot->footswitch_mode != GP100_FOOTSWITCH_MODE_SCENE) ||
        snapshot->scene_count > GP100_SONG_SCENES ||
        (snapshot->expression_active &&
         (unsigned)snapshot->expression_pedal.family >= GP100_EFFECT_FAMILY_COUNT &&
         snapshot->expression_pedal.algorithm != GP100_PATCH_UNKNOWN_ALGORITHM) ||
        snapshot->master_volume > 100u || snapshot->tempo_bpm < 40u ||
        snapshot->tempo_bpm > 250u || snapshot->preset_volume > 100u) {
        return false;
    }
    if (snapshot->native) {
        for (size_t i = 0; i < GP100_PLAY_STOMP_SWITCH_COUNT; ++i) {
            if (snapshot->stomp_count[i] > GP100_PATCH_MAX_BLOCKS) {
                return false;
            }
            for (size_t j = 0; j < snapshot->stomp_count[i]; ++j) {
                const gp100_play_effect_t *pedal = &snapshot->stomp_effects[i][j];
                if ((unsigned)pedal->family >= GP100_EFFECT_FAMILY_COUNT &&
                    pedal->algorithm != GP100_PATCH_UNKNOWN_ALGORITHM) {
                    return false;
                }
            }
        }
        return true;
    }
    for (switch_index = 0u;
         switch_index < GP100_PLAY_STOMP_SWITCH_COUNT;
         ++switch_index) {
        for (assignment = 0u;
             assignment < GP100_PLAY_STOMP_ASSIGNMENTS_PER_SWITCH;
             ++assignment) {
            uint16_t family =
                snapshot->stomp_family[switch_index][assignment];
            if (family != GP100_PLAY_UNASSIGNED_FAMILY &&
                family >= GP100_EFFECT_FAMILY_COUNT) {
                return false;
            }
        }
    }
    return true;
}

bool gp100_play_screen_snapshot_from_records(
    gp100_play_screen_snapshot_t *snapshot,
    uint16_t logical_preset,
    const gp100_preset_record_t *preset,
    const gp100_settings_record_t *settings,
    bool preset_modified,
    bool drum_enabled)
{
    gp100_play_screen_snapshot_t next;
    gp100_expression_pedal_target_t pedal_target;
    int16_t setting;
    size_t index;
    size_t assignment;

    if (snapshot == NULL || preset == NULL || settings == NULL ||
        logical_preset >= GP100_TOTAL_LOGICAL_PRESETS) {
        return false;
    }
    memset(&next, 0, sizeof(next));
    next.logical_preset = logical_preset;
    gp100_preset_name(preset, next.preset_name);
    next.tempo_bpm = gp100_preset_tempo_bpm(preset);
    next.tempo_global = gp100_settings_get_i16(settings, GP100_SETTINGS_TEMPO_SOURCE, &setting) && setting == 1;
    next.preset_volume = gp100_preset_level(preset);
    if (!gp100_settings_get_i16(
            settings, GP100_SETTINGS_FOOTSWITCH_MODE, &setting) ||
        (setting != GP100_FOOTSWITCH_MODE_PATCH &&
         setting != GP100_FOOTSWITCH_MODE_STOMP &&
         setting != GP100_FOOTSWITCH_MODE_MOMENTARY &&
         setting != GP100_FOOTSWITCH_MODE_SCENE)) {
        return false;
    }
    next.footswitch_mode = (gp100_footswitch_mode_t)setting;
    if (!gp100_settings_get_i16(
            settings, GP100_SETTINGS_MASTER_VOLUME, &setting) ||
        setting < 0 || setting > 100) {
        return false;
    }
    next.master_volume = (uint16_t)setting;
    next.phones = gp100_settings_phones_active(settings);
    next.native = gp100_patch_is_native(preset);
    if (next.native) {
        uint8_t shown_ids[GP100_PLAY_STOMP_SWITCH_COUNT][GP100_PATCH_MAX_BLOCKS];
        for (size_t i = 0u; i < gp100_patch_count(preset); ++i) {
            gp100_patch_block_t block;
            if (!gp100_patch_block_at(preset, i, &block)) {
                return false;
            }
            const bool available = gp100_effect_available(block.family, block.algorithm);
            next.unavailable_effects |= !available;
            next.chain[next.chain_count++] = (gp100_play_effect_t){
                .family = block.family, .algorithm = block.algorithm, .enabled = available && block.enabled
            };
            for (size_t sw = 0; sw < GP100_PLAY_STOMP_SWITCH_COUNT; ++sw) {
                if ((block.footswitches & (1u << sw)) != 0u) {
                    const uint8_t pos = next.stomp_count[sw]++;
                    shown_ids[sw][pos] = block.id;
                    next.stomp_effects[sw][pos] = (gp100_play_effect_t){
                        .family = block.family, .algorithm = block.algorithm,
                        .enabled = available && block.enabled
                    };
                }
            }
        }
        /* The knobs on the footswitches: on the picture of their effect, which is there once. */
        for (size_t i = 0u; i < GP100_PATCH_KNOB_SWITCHES; ++i) {
            gp100_patch_knob_switch_t knob_switch;
            gp100_patch_block_t block;
            if (!gp100_patch_knob_switch_at(preset, i, &knob_switch, &block)) {
                continue;
            }
            const size_t sw = knob_switch.footswitch;
            size_t pos = 0u;
            while (pos < next.stomp_count[sw] && shown_ids[sw][pos] != block.id) {
                ++pos;
            }
            if (pos == next.stomp_count[sw]) {      /* never more than the chain has effects */
                next.stomp_effects[sw][pos] = (gp100_play_effect_t){
                    .family = block.family, .algorithm = block.algorithm, .knob_only = true,
                    .enabled = gp100_effect_available(block.family, block.algorithm) && block.enabled
                };
                shown_ids[sw][pos] = block.id;
                ++next.stomp_count[sw];
            }
            next.stomp_effects[sw][pos].knob = true;
            next.stomp_effects[sw][pos].knob_second |= knob_switch.active;
        }
    } else {
        for (index = 0u; index < GP100_EFFECT_FAMILY_COUNT; ++index) {
            if (!gp100_preset_effect_enabled(
                    preset, (gp100_effect_family_t)index,
                    &next.effect_enabled[index])) {
                return false;
            }
        }
        for (index = 0u; index < GP100_PLAY_STOMP_SWITCH_COUNT; ++index) {
            for (assignment = 0u;
                 assignment < GP100_PLAY_STOMP_ASSIGNMENTS_PER_SWITCH;
                 ++assignment) {
                if (!gp100_preset_control_assignment(
                        preset, index, assignment,
                        &next.stomp_family[index][assignment])) {
                    return false;
                }
            }
        }
    }
    if (!gp100_preset_expression_pedal_target(
            preset, &pedal_target)) {
        return false;
    }
    /* The effect that the toe switch turns on and off, else the first one the pedal moves. */
    gp100_patch_block_t linked_pedal;
    const bool linked = gp100_patch_expression_get(preset, NULL, &linked_pedal);
    for (size_t i = 0u; i < GP100_PATCH_EXPRESSION_LINKS; ++i) {
        gp100_patch_block_t block;
        if (gp100_patch_expression_at(preset, i, NULL, &block) && block.footswitches == GP100_PATCH_FOOTSWITCH_EXP) {
            linked_pedal = block;
        }
    }
    if (pedal_target == GP100_EXPRESSION_PEDAL_EFFECT && linked) {
        next.expression_active = true;
        next.expression_pedal = (gp100_play_effect_t){
            .family = linked_pedal.family,
            .algorithm = linked_pedal.algorithm,
            .enabled = linked_pedal.enabled &&
                       gp100_effect_available(linked_pedal.family, linked_pedal.algorithm)
        };
    }
    next.preset_modified = preset_modified;
    next.drum_enabled = drum_enabled;
    if (!snapshot_is_valid(&next)) {
        return false;
    }
    *snapshot = next;
    return true;
}

static uint16_t stepped_value(uint16_t value,
                              uint16_t minimum,
                              uint16_t maximum,
                              bool increase,
                              uint8_t amount)
{
    unsigned adjusted;

    if (increase) {
        adjusted = (unsigned)value + amount;
        return (uint16_t)(adjusted > maximum ? maximum : adjusted);
    }
    return amount > value - minimum
        ? minimum
        : (uint16_t)(value - amount);
}

uint16_t gp100_play_adjacent_preset(uint16_t position, bool increase)
{
    return (uint16_t)((position + (increase ? 1u : GP100_USER_PRESETS - 1u)) % GP100_USER_PRESETS);
}

gp100_play_action_result_t gp100_play_adjust(
    gp100_settings_record_t *settings,
    gp100_preset_record_t *preset,
    uint16_t *logical_preset,
    gp100_play_control_t control,
    bool increase,
    uint8_t detent_count)
{
    uint16_t previous;
    uint16_t adjusted;
    int16_t setting;

    if (settings == NULL || preset == NULL || logical_preset == NULL ||
        *logical_preset >= GP100_TOTAL_LOGICAL_PRESETS ||
        (unsigned)control > (unsigned)GP100_PLAY_CONTROL_PRESET) {
        return GP100_PLAY_ACTION_INVALID;
    }
    switch (control) {
    case GP100_PLAY_CONTROL_MASTER_VOLUME:
        if (!gp100_settings_get_i16(
                settings, GP100_SETTINGS_MASTER_VOLUME, &setting) ||
            setting < 0 || setting > 99) {
            return GP100_PLAY_ACTION_INVALID;
        }
        previous = (uint16_t)setting;
        adjusted = stepped_value(
            previous, 0u, 99u, increase, detent_count);
        if (adjusted == previous) {
            return GP100_PLAY_ACTION_UNCHANGED;
        }
        if (!gp100_settings_set_i16(
                settings, GP100_SETTINGS_MASTER_VOLUME,
                (int16_t)adjusted)) {
            return GP100_PLAY_ACTION_INVALID;
        }
        gp100_settings_update_crc(settings);
        return GP100_PLAY_ACTION_SETTINGS_CHANGED;
    case GP100_PLAY_CONTROL_TEMPO:
        previous = gp100_preset_tempo_bpm(preset);
        if (previous < 40u || previous > 250u) {
            return GP100_PLAY_ACTION_INVALID;
        }
        adjusted = stepped_value(
            previous, 40u, 250u, increase, detent_count);
        if (adjusted == previous) {
            return GP100_PLAY_ACTION_UNCHANGED;
        }
        if (!gp100_preset_set_tempo_bpm(preset, adjusted)) {
            return GP100_PLAY_ACTION_INVALID;
        }
        gp100_preset_update_crc(preset);
        return GP100_PLAY_ACTION_PRESET_CHANGED;
    case GP100_PLAY_CONTROL_PRESET_VOLUME:
        previous = gp100_preset_level(preset);
        if (previous > 99u) {
            return GP100_PLAY_ACTION_INVALID;
        }
        adjusted = stepped_value(
            previous, 0u, 99u, increase, detent_count);
        if (adjusted == previous) {
            return GP100_PLAY_ACTION_UNCHANGED;
        }
        if (!gp100_preset_set_level(preset, adjusted)) {
            return GP100_PLAY_ACTION_INVALID;
        }
        gp100_preset_update_crc(preset);
        return GP100_PLAY_ACTION_PRESET_CHANGED;
    case GP100_PLAY_CONTROL_PRESET:
        *logical_preset = gp100_play_adjacent_preset(*logical_preset, increase);
        return GP100_PLAY_ACTION_SELECT_PRESET;
    default:
        return GP100_PLAY_ACTION_INVALID;
    }
}

static uint16_t s_songHome = GP100_USER_PRESETS;      /* whose song SCENE mode goes through; GP100_USER_PRESETS = not known */
static uint16_t s_sceneAt = GP100_USER_PRESETS;       /* the preset that played there last */

gp100_play_action_result_t gp100_play_footswitch(
    const gp100_settings_record_t *settings,
    gp100_preset_record_t *preset,
    uint16_t *logical_preset,
    size_t footswitch)
{
    int16_t mode;
    size_t assignment;
    bool toggled = false;

    if (settings == NULL || preset == NULL || logical_preset == NULL ||
        *logical_preset >= GP100_TOTAL_LOGICAL_PRESETS ||
        footswitch >= GP100_PLAY_STOMP_SWITCH_COUNT ||
        !gp100_settings_get_i16(
            settings, GP100_SETTINGS_FOOTSWITCH_MODE, &mode)) {
        return GP100_PLAY_ACTION_INVALID;
    }
    if (mode == GP100_FOOTSWITCH_MODE_SCENE) {
        uint8_t song[GP100_SONG_SCENES];
        const uint16_t count = gp100_play_song(*logical_preset, song);
        if (count > 1u) {
            uint16_t at = 0u;
            while (at < count && song[at] != *logical_preset) ++at;
            *logical_preset = song[(at + (footswitch != 0u ? 1u : count - 1u)) % count];
            s_sceneAt = *logical_preset;
            return GP100_PLAY_ACTION_SELECT_PRESET;
        }
    }
    /* In SCENE mode a preset without scenes is left as in PATCH mode. */
    if (mode == GP100_FOOTSWITCH_MODE_PATCH || mode == GP100_FOOTSWITCH_MODE_SCENE) {
        *logical_preset = gp100_play_adjacent_preset(
            *logical_preset, footswitch != 0u);
        return GP100_PLAY_ACTION_SELECT_PRESET;
    }
    if (mode != GP100_FOOTSWITCH_MODE_STOMP && mode != GP100_FOOTSWITCH_MODE_MOMENTARY) {
        return GP100_PLAY_ACTION_INVALID;
    }
    if (gp100_patch_is_native(preset)) {
        return gp100_patch_toggle_footswitch(preset, footswitch)
            ? GP100_PLAY_ACTION_PRESET_CHANGED : GP100_PLAY_ACTION_UNCHANGED;
    }
    for (assignment = 0u;
         assignment < GP100_PLAY_STOMP_ASSIGNMENTS_PER_SWITCH;
         ++assignment) {
        uint16_t family;
        bool enabled;

        if (!gp100_preset_control_assignment(
                preset, footswitch, assignment, &family)) {
            return GP100_PLAY_ACTION_INVALID;
        }
        if (family == GP100_PLAY_UNASSIGNED_FAMILY) {
            continue;
        }
        if (!gp100_preset_effect_enabled(
                preset, (gp100_effect_family_t)family, &enabled) ||
            !gp100_preset_set_effect_enabled(
                preset, (gp100_effect_family_t)family, !enabled)) {
            return GP100_PLAY_ACTION_INVALID;
        }
        toggled = true;
    }
    if (!toggled) {
        return GP100_PLAY_ACTION_UNCHANGED;
    }
    gp100_preset_update_crc(preset);
    return GP100_PLAY_ACTION_PRESET_CHANGED;
}

static gp100_play_song_reader_t s_songReader;

void gp100_play_set_song_reader(gp100_play_song_reader_t reader)
{
    s_songReader = reader;
}

uint16_t gp100_play_song(uint16_t position, uint8_t positions[GP100_SONG_SCENES])
{
    const uint16_t count = s_songReader != NULL ? s_songReader(position, s_songHome, positions) : 0u;
    if (count == 0u) {
        positions[0] = (uint8_t)position;
        return 1u;
    }
    s_songHome = positions[0];
    s_sceneAt = position;
    return count;
}

void gp100_play_forget_song(void)
{
    s_songHome = GP100_USER_PRESETS;
}

void gp100_play_outside_scenes(uint16_t position)
{
    if (position != s_sceneAt) gp100_play_forget_song();
}

static bool s_leftHoldTapTempo;
static bool s_patchFromScene;      /* PATCH was reached by a hold in SCENE: the next hold goes back there */

void gp100_play_set_left_hold_tap_tempo(bool enabled)
{
    s_leftHoldTapTempo = enabled;
}

gp100_play_action_result_t gp100_play_footswitch_hold(
    gp100_settings_record_t *settings,
    bool *tap_tempo_enabled,
    uint32_t *tap_count,
    uint32_t *last_tap_tick,
    size_t footswitch,
    uint32_t event_tick)
{
    int16_t mode;

    if (settings == NULL || tap_tempo_enabled == NULL || tap_count == NULL ||
        last_tap_tick == NULL ||
        footswitch >= GP100_PLAY_STOMP_SWITCH_COUNT) {
        return GP100_PLAY_ACTION_INVALID;
    }
    /* Build option (stock behaviour): holding the left footswitch toggles tap tempo. */
    if (s_leftHoldTapTempo && footswitch == 0u) {
        *tap_tempo_enabled = !*tap_tempo_enabled;
        *tap_count = 0u;
        *last_tap_tick = event_tick;
        return GP100_PLAY_ACTION_TAP_TEMPO_TOGGLED;
    }
    /* Otherwise holding either footswitch switches Patch/Stomp (not in Momentary). The only exception is a tap-tempo
     * mode that is already active: then a hold (either switch) just leaves it. */
    if (*tap_tempo_enabled) {
        *tap_tempo_enabled = false;
        *tap_count = 0u;
        *last_tap_tick = event_tick;
        return GP100_PLAY_ACTION_TAP_TEMPO_TOGGLED;
    }
    if (!gp100_settings_get_i16(
            settings, GP100_SETTINGS_FOOTSWITCH_MODE, &mode) ||
        (mode != GP100_FOOTSWITCH_MODE_PATCH &&
         mode != GP100_FOOTSWITCH_MODE_STOMP &&
         mode != GP100_FOOTSWITCH_MODE_MOMENTARY &&
         mode != GP100_FOOTSWITCH_MODE_SCENE)) {
        return GP100_PLAY_ACTION_INVALID;
    }
    if (mode == GP100_FOOTSWITCH_MODE_MOMENTARY) {
        return GP100_PLAY_ACTION_UNCHANGED;     /* holding is how Momentary is played: it never leaves the mode */
    }
    const bool back = mode == GP100_FOOTSWITCH_MODE_PATCH && s_patchFromScene;
    if (!gp100_settings_set_i16(
            settings, GP100_SETTINGS_FOOTSWITCH_MODE,
            back ? GP100_FOOTSWITCH_MODE_SCENE
            : mode == GP100_FOOTSWITCH_MODE_PATCH
                ? GP100_FOOTSWITCH_MODE_STOMP
                : GP100_FOOTSWITCH_MODE_PATCH)) {
        return GP100_PLAY_ACTION_INVALID;
    }
    s_patchFromScene = mode == GP100_FOOTSWITCH_MODE_SCENE;
    gp100_settings_update_crc(settings);
    return GP100_PLAY_ACTION_SETTINGS_CHANGED;
}

gp100_play_action_result_t gp100_play_tap_tempo(
    gp100_preset_record_t *preset,
    uint32_t *tap_count,
    uint32_t *last_tap_tick,
    uint32_t event_tick)
{
    uint32_t interval_ms;
    uint32_t bpm;

    if (preset == NULL || tap_count == NULL || last_tap_tick == NULL) {
        return GP100_PLAY_ACTION_INVALID;
    }
    if (*tap_count == 0u) {
        interval_ms = 500u;
        *tap_count = 1u;
    } else {
        interval_ms = event_tick - *last_tap_tick;
        if (interval_ms > 2000u) {
            *last_tap_tick = event_tick;
            *tap_count = 1u; /* a pause starts a fresh run: do not blend with the old tempo */
            return GP100_PLAY_ACTION_TAP_TEMPO_ARMED;
        }
        if (interval_ms < 240u) {
            interval_ms = 240u;
        } else if (interval_ms > 1500u) {
            interval_ms = 1500u;
        }
        /* Smooth over the taps so far: blend with the interval of the tempo set by the previous taps
         * (the first interval after the arming tap is used as is). */
        if (*tap_count >= 2u) {
            const uint32_t previous_bpm = gp100_preset_tempo_bpm(preset);
            if (previous_bpm >= 40u) {
                interval_ms = (interval_ms + 60000u / previous_bpm + 1u) / 2u;
            }
        }
        if (*tap_count < 0xFFFFu) {
            ++*tap_count;
        }
    }
    *last_tap_tick = event_tick;
    bpm = (60000u + interval_ms / 2u) / interval_ms;
    if (!gp100_preset_set_tempo_bpm(preset, (uint16_t)bpm)) {
        return GP100_PLAY_ACTION_INVALID;
    }
    gp100_preset_update_crc(preset);
    return GP100_PLAY_ACTION_TAP_TEMPO_APPLIED;
}

gp100_play_mode_result_t gp100_play_handle_mode_event(
    const gp100_event_t *event,
    bool *drum_enabled,
    gp100_ui_mode_t *next_mode)
{
    gp100_ui_control_event_t decoded;
    gp100_ui_mode_t target;

    if (event == NULL || drum_enabled == NULL || next_mode == NULL ||
        !gp100_decode_ui_control_event(event, &decoded)) {
        return GP100_PLAY_MODE_INVALID;
    }
    if (decoded.kind == GP100_UI_CONTROL_FOOTSWITCH_PAIR) {
        if (decoded.action == GP100_BUTTON_RELEASE) {
            *next_mode = GP100_UI_MODE_TUNER;
            return GP100_PLAY_MODE_CHANGED;
        }
        if (decoded.action == GP100_BUTTON_REPEAT) {
            *next_mode = GP100_UI_MODE_LOOPER;
            return GP100_PLAY_MODE_CHANGED;
        }
        return GP100_PLAY_MODE_UNHANDLED;
    }
    if (decoded.kind != GP100_UI_CONTROL_BUTTON) {
        return GP100_PLAY_MODE_UNHANDLED;
    }
    if (decoded.control == GP100_BUTTON_DRUM) {
        if (decoded.action == GP100_BUTTON_RELEASE) {
            *drum_enabled = !*drum_enabled;
            return GP100_PLAY_MODE_DRUM_TOGGLED;
        }
        if (decoded.action == GP100_BUTTON_HOLD) {
            *next_mode = GP100_UI_MODE_DRUM;
            return GP100_PLAY_MODE_CHANGED;
        }
        return GP100_PLAY_MODE_UNHANDLED;
    }
    if (decoded.action != GP100_BUTTON_RELEASE) {
        return GP100_PLAY_MODE_UNHANDLED;
    }
    switch ((gp100_button_id_t)decoded.control) {
    case GP100_BUTTON_GLOBAL:
        target = GP100_UI_MODE_GLOBAL;
        break;
    case GP100_BUTTON_EDIT:
    case GP100_BUTTON_PARA:
        target = GP100_UI_MODE_EDIT;
        break;
    case GP100_BUTTON_SAVE:
        target = GP100_UI_MODE_SAVE;
        break;
    default:
        return GP100_PLAY_MODE_UNHANDLED;
    }
    *next_mode = target;
    return GP100_PLAY_MODE_CHANGED;
}

static gp100_play_event_result_t play_action_event_result(
    gp100_play_action_result_t result)
{
    switch (result) {
    case GP100_PLAY_ACTION_SETTINGS_CHANGED:
        return GP100_PLAY_EVENT_SETTINGS_CHANGED;
    case GP100_PLAY_ACTION_PRESET_CHANGED:
        return GP100_PLAY_EVENT_PRESET_CHANGED;
    case GP100_PLAY_ACTION_SELECT_PRESET:
        return GP100_PLAY_EVENT_PRESET_SELECTED;
    case GP100_PLAY_ACTION_TAP_TEMPO_TOGGLED:
        return GP100_PLAY_EVENT_TAP_TEMPO_TOGGLED;
    case GP100_PLAY_ACTION_TAP_TEMPO_ARMED:
        return GP100_PLAY_EVENT_TAP_TEMPO_ARMED;
    case GP100_PLAY_ACTION_TAP_TEMPO_APPLIED:
        return GP100_PLAY_EVENT_TAP_TEMPO_APPLIED;
    case GP100_PLAY_ACTION_UNCHANGED:
        return GP100_PLAY_EVENT_UNHANDLED;
    default:
        return GP100_PLAY_EVENT_INVALID;
    }
}

gp100_play_event_result_t gp100_play_handle_event(
    gp100_settings_record_t *settings,
    gp100_preset_record_t *preset,
    uint16_t *logical_preset,
    bool *drum_enabled,
    bool *tap_tempo_enabled,
    bool *footswitch_release_pending,
    uint32_t *tap_count,
    uint32_t *last_tap_tick,
    const gp100_event_t *event,
    gp100_ui_mode_t *next_mode)
{
    gp100_ui_control_event_t decoded;
    gp100_play_action_result_t action;
    gp100_play_mode_result_t mode;

    if (settings == NULL || preset == NULL || logical_preset == NULL ||
        drum_enabled == NULL || tap_tempo_enabled == NULL ||
        footswitch_release_pending == NULL || tap_count == NULL ||
        last_tap_tick == NULL ||
        event == NULL || next_mode == NULL ||
        !gp100_decode_ui_control_event(event, &decoded)) {
        return GP100_PLAY_EVENT_INVALID;
    }
    if (decoded.kind == GP100_UI_CONTROL_ENCODER) {
        if (decoded.control > GP100_ENCODER_PARA) {
            return GP100_PLAY_EVENT_INVALID;
        }
        action = gp100_play_adjust(
            settings, preset, logical_preset,
            (gp100_play_control_t)decoded.control,
            decoded.action == GP100_BUTTON_PRESS,
            decoded.amount);
        return play_action_event_result(action);
    }
    if (decoded.kind == GP100_UI_CONTROL_BUTTON &&
        decoded.action == GP100_BUTTON_RELEASE) {
        const bool suppress_footswitch = *footswitch_release_pending;
        *footswitch_release_pending = false;
        if (decoded.control <= GP100_BUTTON_FOOTSWITCH_PLUS) {
            if (suppress_footswitch) {
                return GP100_PLAY_EVENT_UNHANDLED;
            }
            action = *tap_tempo_enabled
                         ? gp100_play_tap_tempo(
                               preset, tap_count, last_tap_tick, event->value)
                         : gp100_play_footswitch(
                               settings, preset, logical_preset,
                               decoded.control);
            return play_action_event_result(action);
        }
    }
    if (decoded.kind == GP100_UI_CONTROL_BUTTON &&
        decoded.control <= GP100_BUTTON_FOOTSWITCH_PLUS &&
        decoded.action == GP100_BUTTON_HOLD) {
        action = gp100_play_footswitch_hold(
            settings, tap_tempo_enabled, tap_count, last_tap_tick,
            decoded.control, event->value);
        if (action == GP100_PLAY_ACTION_SETTINGS_CHANGED ||
            action == GP100_PLAY_ACTION_TAP_TEMPO_TOGGLED) {
            *footswitch_release_pending = true;
        }
        return play_action_event_result(action);
    }
    /* Holding EXIT changes between the output settings for the jacks and those for headphones. */
    if (decoded.kind == GP100_UI_CONTROL_BUTTON && decoded.control == GP100_BUTTON_EXIT &&
        decoded.action == GP100_BUTTON_HOLD) {
        gp100_settings_switch_output(settings);
        return GP100_PLAY_EVENT_SETTINGS_CHANGED;
    }
    mode = gp100_play_handle_mode_event(
        event, drum_enabled, next_mode);
    switch (mode) {
    case GP100_PLAY_MODE_DRUM_TOGGLED:
        return GP100_PLAY_EVENT_DRUM_TOGGLED;
    case GP100_PLAY_MODE_CHANGED:
        return GP100_PLAY_EVENT_MODE_CHANGED;
    case GP100_PLAY_MODE_UNHANDLED:
        return GP100_PLAY_EVENT_UNHANDLED;
    default:
        return GP100_PLAY_EVENT_INVALID;
    }
}

bool gp100_play_screen_patch_code(uint16_t logical_preset,
                                       char code[GP100_PRESET_CODE_SIZE])
{
    uint16_t number;

    if (code == NULL || logical_preset >= GP100_TOTAL_LOGICAL_PRESETS) {
        return false;
    }
    number = (uint16_t)(logical_preset + 1u);
    *code++ = 'P';
    if (number >= 100u) {
        *code++ = (char)('0' + number / 100u);
    }
    *code++ = (char)('0' + number / 10u % 10u);
    *code++ = (char)('0' + number % 10u);
    *code = '\0';
    return true;
}

const char *gp100_play_screen_family_label(
    gp100_effect_family_t family)
{
    return (unsigned)family < GP100_EFFECT_FAMILY_COUNT
               ? family_labels[(unsigned)family]
               : NULL;
}

bool gp100_play_screen_default_theme(
    gp100_play_screen_theme_t *theme,
    const gp100_bitmap_font_t *large_font,
    const gp100_bitmap_font_t *regular_font,
    const gp100_bitmap_font_t *small_font)
{
    static const uint16_t effect_colors[GP100_EFFECT_FAMILY_COUNT] =
        GP100_UI_EFFECT_COLORS;
    size_t index;

    if (theme == NULL || regular_font == NULL) {
        return false;
    }
    theme->large_font = large_font != NULL ? large_font : regular_font;
    theme->regular_font = regular_font;
    theme->small_font = small_font != NULL ? small_font : regular_font;
    theme->background_rgb565 = GP100_UI_BACKGROUND;
    theme->foreground_rgb565 = GP100_UI_FOREGROUND;
    theme->top_rgb565 = GP100_UI_PANEL;
    theme->middle_rgb565 = GP100_UI_CONTROL;
    theme->bottom_rgb565 = GP100_UI_PANEL;
    theme->track_rgb565 = GP100_UI_TRACK;
    theme->disabled_rgb565 = GP100_UI_MUTED;
    theme->accent_rgb565 = GP100_UI_ACCENT;
    for (index = 0u; index < GP100_EFFECT_FAMILY_COUNT; ++index) {
        theme->effect_rgb565[index] =
            effect_colors[index];
    }
    return true;
}

/* ---- Drawing ---- */

/* The two footswitch boxes in Stomp and Momentary mode. */
enum { kBoxTop = 53, kBoxHeight = 30, kBoxWidth = 76 };

static void draw_pedal(const gp100_kit_t *k, int x, int y, int width, const gp100_play_effect_t *pedal, uint16_t behind,
                       const gp100_play_screen_theme_t *theme)
{
    const int height = (width * (int)GP100_EFFECT_ART_HEIGHT + (int)GP100_EFFECT_ART_WIDTH / 2) / (int)GP100_EFFECT_ART_WIDTH;
    gp100_effect_art_draw(k->c, x, y, (uint16_t)width, (uint16_t)height, pedal->family, pedal->algorithm,
                          pedal->algorithm != GP100_PATCH_UNKNOWN_ALGORITHM ? theme->effect_rgb565[pedal->family]
                                                                            : theme->disabled_rgb565,
                          behind, pedal->enabled);
}

/* What the footswitch did last: the effect is on, or the knob is at its second value. */
static bool stomp_lit(const gp100_play_effect_t *pedal)
{
    return pedal->knob_only ? pedal->knob_second : pedal->enabled;
}

static uint16_t pedal_color(const gp100_play_effect_t *pedal, const gp100_play_screen_theme_t *theme)
{
    return pedal->algorithm == GP100_PATCH_UNKNOWN_ALGORITHM ? theme->disabled_rgb565
        : gp100_effect_art_accent(pedal->family, pedal->algorithm, theme->effect_rgb565[pedal->family]);
}

/* The preset number large in the middle, the ones the footswitches go to beside it. */
static void draw_patch_mode(const gp100_kit_t *k, const gp100_play_screen_snapshot_t *snapshot, const char *code)
{
    char other[GP100_PRESET_CODE_SIZE];
    for (int side = 0; side < 2; ++side) {
        const int x = side == 0 ? 18 : 142;
        if (gp100_play_screen_patch_code(gp100_play_adjacent_preset(snapshot->logical_preset, side == 1), other))
            (void)gp100_kit_text(k, GP100_KIT_TEXT, x, 35, other, 40, SMOOTH_CENTER, k->muted);
        gp100_kit_footswitch(k, x, 53, side == 1, k->muted);
    }
    (void)gp100_smooth_text(k->c, GP100_KIT_HUGE, 80, 24, code, 100, SMOOTH_CENTER, gp100_kit_ink(k, GP100_UI_ACCENT));
    /* Below the footswitches: the whole width, so that every name fits in this font. */
    (void)gp100_smooth_text(k->c, GP100_KIT_MEDIUM, 80, 62, snapshot->preset_name, 156, SMOOTH_CENTER, k->fg);
}

/* A small knob in the corner of the picture: turned down, or up and lit at the second value. */
static void draw_stomp_knob(const gp100_kit_t *k, float x, float y, bool second)
{
    gp100_disc(k->c, x, y, 5.5f, k->bg, 255u);
    gp100_disc(k->c, x, y, 4.5f, second ? gp100_kit_ink(k, GP100_UI_ACCENT) : k->fg, 255u);
    gp100_thick_line(k->c, x, y, second ? x + 2.5f : x - 2.5f, second ? y - 2.5f : y + 2.5f, 1.3f, k->bg, 255u);
}

/* What one footswitch switches: up to eight pictures; a longer list shows six or seven and how many more there are. */
static void draw_stomp_side(const gp100_kit_t *k, const gp100_play_screen_snapshot_t *snapshot, size_t sw, int left,
                            const gp100_play_screen_theme_t *theme)
{
    enum { kTop = kBoxTop, kHeight = kBoxHeight, kWidth = kBoxWidth, kColumns = 4, kGap = 2 };
    const int count = snapshot->stomp_count[sw];
    const gp100_play_effect_t *first = NULL;
    for (int i = 0; i < count && first == NULL; ++i)
        if (snapshot->stomp_effects[sw][i].algorithm != GP100_PATCH_UNKNOWN_ALGORITHM) first = &snapshot->stomp_effects[sw][i];
    /* Mixed groups stay mixed when the switch turns every pedal around: the first one decides how the side looks. */
    const bool lit = first != NULL && stomp_lit(first);
    const uint16_t color = gp100_kit_ink(k, first != NULL ? pedal_color(first, theme) : k->muted);
    const uint16_t fill = lit ? gp100_mix(k->bg, color, 60u) : gp100_mix(k->bg, k->panel, 200u);

    gp100_round_box(k->c, (float)left, kTop, kWidth, kHeight, 6.0f, 0.0f, fill, 255u);
    if (lit) gp100_round_box(k->c, (float)left, kTop, kWidth, kHeight, 6.0f, 1.6f, color, 255u);
    gp100_kit_footswitch(k, left + 11, kTop + kHeight / 2, sw == 1u, lit ? color : k->muted);
    if (count == 0) {
        (void)gp100_kit_text(k, GP100_KIT_TEXT, left + 46, kTop + 12, "Empty", 50, SMOOTH_CENTER, k->muted);
        return;
    }
    const int columns = count < kColumns ? count : kColumns;
    const int rows = count > kColumns ? 2 : 1;
    const int width = columns < 2 ? 15 : columns == 2 ? 22 : columns == 3 ? 17 : rows == 2 ? 12 : 13;
    const int height = (width * 25 + 13) / 27;
    const int shown = count <= 2 * kColumns ? count : count < 2 * kColumns + 9 ? 2 * kColumns - 1 : 2 * kColumns - 2;
    const int inner = left + 21, room = kWidth - 24;
    const bool named = count == 1 && first != NULL;
    const int y = kTop + (kHeight - rows * height - (rows - 1) * kGap - (named ? 9 : 0)) / 2;
    for (int i = 0; i < shown; ++i) {
        const gp100_play_effect_t *pedal = &snapshot->stomp_effects[sw][i];
        const int row = i / kColumns;
        const int in_row = shown < count ? kColumns : shown - row * kColumns < kColumns ? shown - row * kColumns : kColumns;
        const int x = named ? left + 46 - width / 2 : inner + (room - in_row * width - (in_row - 1)) / 2 + (i % kColumns) * (width + 1);
        draw_pedal(k, x, y + row * (height + kGap), width, pedal, fill, theme);
        if (pedal->knob) draw_stomp_knob(k, (float)(x + width) - 1.0f, (float)(y + row * (height + kGap)) + (rows == 2 ? 4.0f : 2.0f), pedal->knob_second);
        if (count > 1 && stomp_lit(pedal))
            gp100_blend_rect(k->c, x + 2, y + row * (height + kGap) + height, width - 4, 1, gp100_kit_ink(k, GP100_UI_ACCENT), 255u);
    }
    if (shown < count) {
        char more[8] = "+";
        (void)gp100_kit_number(more + 1, (unsigned)(count - shown));
        (void)gp100_smooth_text(k->c, GP100_KIT_SMALL, (inner + (shown - kColumns) * (width + 1) + left + kWidth) / 2 - 1, y + height + kGap + 2, more, 26, SMOOTH_CENTER, k->fg);
    }
    if (named) {
        const char *name = gp100_effect_algorithm_short_name(first->family, first->algorithm);
        if (name == NULL) name = family_labels[first->family];
        (void)gp100_kit_text(k, GP100_KIT_TEXT, left + 46, y + height + 1, name, 54, SMOOTH_CENTER, lit ? k->fg : k->muted);
    }
}

/* A preset from the original firmware: the names of the effect groups on each footswitch. */
static void draw_stock_side(const gp100_kit_t *k, const gp100_play_screen_snapshot_t *snapshot, size_t sw, int left,
                            const gp100_play_screen_theme_t *theme)
{
    bool lit = false, any = false;
    for (size_t i = 0u; i < GP100_PLAY_STOMP_ASSIGNMENTS_PER_SWITCH; ++i) {
        const uint16_t family = snapshot->stomp_family[sw][i];
        if (family == GP100_PLAY_UNASSIGNED_FAMILY) continue;
        if (!any) lit = snapshot->effect_enabled[family];
        any = true;
    }
    gp100_round_box(k->c, (float)left, kBoxTop, kBoxWidth, kBoxHeight, 6.0f, 0.0f, k->panel, 255u);
    if (lit) gp100_round_box(k->c, (float)left, kBoxTop, kBoxWidth, kBoxHeight, 6.0f, 1.6f, gp100_kit_ink(k, GP100_UI_ACCENT), 255u);
    gp100_kit_footswitch(k, left + 11, kBoxTop + 9, sw == 1u, k->muted);
    for (size_t i = 0u; i < GP100_PLAY_STOMP_ASSIGNMENTS_PER_SWITCH; ++i) {
        const uint16_t family = snapshot->stomp_family[sw][i];
        if (family == GP100_PLAY_UNASSIGNED_FAMILY) continue;
        (void)gp100_kit_text(k, GP100_KIT_SMALL, left + 15 + (int)i * 23, kBoxTop + 19, family_labels[family], 24, SMOOTH_CENTER,
                                snapshot->effect_enabled[family] ? gp100_kit_ink(k, theme->effect_rgb565[family]) : k->muted);
    }
}

/* Above the boxes of the footswitches: the number and the name of the preset. */
static void draw_headline(const gp100_kit_t *k, const gp100_play_screen_snapshot_t *snapshot, const char *code)
{
    /* As in Patch mode: the number large in the middle, a little to the left when there is a tag in the corner. Names that
     * are too wide for the large letters get smaller ones; a warning below (see draw_chain_lights) needs the name higher up. */
    const bool tag = snapshot->io_warning != NULL || snapshot->usb_shed != 0u;
    const bool both = snapshot->io_warning != NULL && snapshot->usb_shed != 0u;      /* "I/O" is in the second row then */
    const bool warning = snapshot->io_warning != NULL || snapshot->unavailable_effects;
    const bool wide = gp100_smooth_width(GP100_KIT_BIG, snapshot->preset_name) > 155;
    (void)gp100_smooth_text(k->c, GP100_KIT_HUGE, tag ? both ? 72 : 75 : 80, 3, code, 100, SMOOTH_CENTER, gp100_kit_ink(k, GP100_UI_ACCENT));
    (void)gp100_kit_text(k, wide ? GP100_KIT_MEDIUM : GP100_KIT_BIG, 80, (warning ? 28 : 30) + (wide ? 2 : 0),
                         snapshot->preset_name, 154, SMOOTH_CENTER, k->fg);
}

static void draw_stomp_mode(const gp100_kit_t *k, const gp100_play_screen_snapshot_t *snapshot, const char *code,
                            const gp100_play_screen_theme_t *theme)
{
    draw_headline(k, snapshot, code);
    for (size_t sw = 0u; sw < GP100_PLAY_STOMP_SWITCH_COUNT; ++sw) {
        const int left = sw == 0u ? 3 : 81;
        if (snapshot->native) draw_stomp_side(k, snapshot, sw, left, theme);
        else draw_stock_side(k, snapshot, sw, left, theme);
    }
}

/* The scenes of the song side by side, the one that plays filled. */
static void draw_scene_mode(const gp100_kit_t *k, const gp100_play_screen_snapshot_t *snapshot, const char *code)
{
    enum { kGap = 2, kRow = 2 * kBoxWidth + kGap };
    const int count = snapshot->scene_count, width = (kRow - kGap * (count - 1)) / count;
    draw_headline(k, snapshot, code);
    for (int i = 0; i < count; ++i) {
        const bool playing = i == (int)snapshot->scene;
        const int x = 3 + i * (width + kGap);
        const char number[2] = {(char)('1' + i), '\0'};
        gp100_round_box(k->c, (float)x, kBoxTop, (float)width, kBoxHeight, 6.0f, 0.0f,
                        playing ? gp100_kit_ink(k, GP100_UI_ACCENT) : gp100_mix(k->bg, k->panel, 200u), 255u);
        (void)gp100_smooth_text(k->c, GP100_KIT_MEDIUM, x + width / 2, kBoxTop + 2, number, width, SMOOTH_CENTER, playing ? k->bg : k->fg);
        (void)gp100_smooth_text(k->c, GP100_KIT_TEXT, x + width / 2, kBoxTop + 17, snapshot->scene_names[i], width - 4, SMOOTH_CENTER,
                                playing ? k->bg : k->muted);
    }
}

/* The chain as a row of small lights, or what is wrong with the preset or the outputs. */
static void draw_chain_lights(const gp100_kit_t *k, const gp100_play_screen_snapshot_t *snapshot, int y,
                              const gp100_play_screen_theme_t *theme)
{
    uint16_t colors[GP100_PATCH_MAX_BLOCKS];
    uint8_t alpha[GP100_PATCH_MAX_BLOCKS];
    const char *warning = snapshot->unavailable_effects ? "Unavailable FX" : snapshot->io_warning;
    if (warning != NULL) {
        (void)gp100_kit_text(k, GP100_KIT_TEXT, 80, y - 3, warning, 150, SMOOTH_CENTER, gp100_kit_ink(k, GP100_UI_ACCENT));
        return;
    }
    for (size_t i = 0u; i < snapshot->chain_count; ++i) {
        colors[i] = pedal_color(&snapshot->chain[i], theme);
        alpha[i] = snapshot->chain[i].enabled ? 230u : 70u;
    }
    gp100_kit_ticks(k, y, colors, alpha, snapshot->chain_count, snapshot->chain_count);
}

static void draw_controls(const gp100_kit_t *k, const gp100_play_screen_snapshot_t *snapshot)
{
    char master[8], tempo[8], volume[8];
    (void)gp100_kit_number(master, snapshot->master_volume);
    (void)gp100_kit_number(tempo, snapshot->tempo_bpm);
    (void)gp100_kit_number(volume, snapshot->preset_volume);
    /* Tap-tempo mode: the BPM dial flashes on the beat. */
    const uint16_t beat = snapshot->tap_mode ? (snapshot->tap_flash ? GP100_UI_DANGER : GP100_UI_ACCENT)
                          : snapshot->tempo_global ? GP100_UI_MODE_LOOPER_COLOR : 0u;
    const gp100_kit_knob_t knobs[3] = {
        {GP100_KIT_DIAL, snapshot->phones ? "Phones" : "Master", master, (float)snapshot->master_volume / 100.0f,
         snapshot->phones ? GP100_UI_MODE_LOOPER_COLOR : 0u},
        {GP100_KIT_DIAL, snapshot->tap_mode ? (snapshot->tempo_global ? "G Tap" : "Tap") : snapshot->tempo_global ? "G BPM" : "BPM",
         tempo, ((float)snapshot->tempo_bpm - 40.0f) / 210.0f, beat},
        {GP100_KIT_DIAL, "P-Vol", volume, (float)snapshot->preset_volume / 100.0f, 0u}
    };
    gp100_kit_knobs(k, knobs, GP100_UI_ACCENT, GP100_KIT_KNOBS_LOW);
}

/* A short message over the footswitch area; the knobs stay in sight. */
static void draw_notice(const gp100_kit_t *k, uint16_t color, const char *title, const char *line_1, const char *line_2)
{
    const char *const lines[] = {line_1, line_2};
    gp100_kit_message(k, 30, 49, color, title, lines, 2u);
}

/* Shown after PARA was turned with unsaved edits: tall, so that it can also say where the warning is turned off. */
bool gp100_play_screen_draw_unsaved_warning(gp100_display_canvas_t *canvas)
{
    static const char *const lines[] = {"Turn PARA again to go on", "Unsaved edits get lost", "To stop this warning:",
                                        "Global > Editing"};
    if (canvas == NULL) return false;
    const gp100_kit_t k = gp100_kit_over(canvas);
    gp100_kit_message(&k, 26, 74, GP100_UI_DANGER, "Unsaved changes", lines, 4u);
    return true;
}

/* The whole screen while PARA is held to lock or unlock: the ring fills until the lock changes. Locked now = unlocking. */
static void draw_lock_progress(gp100_display_canvas_t *canvas, const gp100_play_screen_snapshot_t *snapshot)
{
    const gp100_kit_t k = gp100_kit_begin(canvas);
    const uint16_t accent = gp100_kit_ink(&k, GP100_UI_ACCENT);
    const unsigned percent = snapshot->lock_progress_percent > 100u ? 100u : snapshot->lock_progress_percent;
    char text[8];
    const size_t length = gp100_kit_number(text, percent);
    text[length] = '%';
    text[length + 1u] = '\0';
    gp100_kit_glow(&k, 80, 48, 80, 50, GP100_UI_ACCENT, 40u + percent);
    gp100_gauge(canvas, 80.5f, 50.5f, 36.0f, 5.0f, 0.0f, 1.0f, k.faint);
    if (percent != 0u) gp100_gauge(canvas, 80.5f, 50.5f, 36.0f, 5.0f, 0.0f, (float)percent / 100.0f, accent);
    gp100_kit_padlock(&k, 80, 47, 3, accent, snapshot->locked);
    (void)gp100_kit_text(&k, GP100_KIT_TEXT, 80, 76, text, 40, SMOOTH_CENTER, k.fg);
    (void)gp100_kit_text(&k, GP100_KIT_BIG, 80, 94, snapshot->locked ? "Unlocking" : "Locking", 150, SMOOTH_CENTER, k.fg);
    (void)gp100_kit_text(&k, GP100_KIT_TEXT, 80, 115, "Keep holding PARA", 150, SMOOTH_CENTER, k.muted);
}

bool gp100_play_screen_render(
    gp100_display_canvas_t *canvas,
    const gp100_play_screen_snapshot_t *snapshot,
    const gp100_play_screen_theme_t *theme)
{
    char code[GP100_PRESET_CODE_SIZE];

    if (canvas == NULL || theme == NULL || !snapshot_is_valid(snapshot) ||
        canvas->width < GP100_UI_LOGICAL_WIDTH ||
        canvas->height < GP100_UI_LOGICAL_HEIGHT ||
        !gp100_play_screen_patch_code(snapshot->logical_preset, code)) {
        return false;
    }
    if (snapshot->lock_progress) {
        draw_lock_progress(canvas, snapshot);
        return true;
    }
    const gp100_kit_t k = gp100_kit_begin(canvas);
    const uint16_t accent = gp100_kit_ink(&k, GP100_UI_ACCENT);
    const bool scenes = snapshot->footswitch_mode == GP100_FOOTSWITCH_MODE_SCENE && snapshot->scene_count > 1u;
    /* A preset without scenes looks the same in Scene mode as in Patch mode. */
    const bool patch = !scenes && (snapshot->footswitch_mode == GP100_FOOTSWITCH_MODE_PATCH ||
                                   snapshot->footswitch_mode == GP100_FOOTSWITCH_MODE_SCENE);
    if (patch) gp100_kit_glow(&k, 80, 38, 84, 44, GP100_UI_ACCENT, k.light ? 90u : 70u);
    else gp100_kit_glow(&k, 80, 24, 100, 34, GP100_UI_ACCENT, k.light ? 80u : 60u);
    int x = 4;
    if (snapshot->locked) {
        gp100_kit_padlock(&k, 8, 7, 1, accent, false);
        x = patch ? 15 + gp100_kit_text(&k, GP100_KIT_TEXT, 15, 3, "Locked", 60, SMOOTH_LEFT, accent) + 4 : 17;
    }
    if (snapshot->preset_modified) {
        gp100_disc(canvas, (float)x + 2.0f, 7.0f, 2.0f, accent, 255u);
        if (patch && !snapshot->locked) (void)gp100_kit_text(&k, GP100_KIT_TEXT, x + 7, 3, "Unsaved", 60, SMOOTH_LEFT, k.muted);
    }
    gp100_kit_tags(&k, NULL, snapshot->io_warning != NULL, snapshot->usb_shed, !patch);
    if (patch) {
        draw_patch_mode(&k, snapshot, code);
    } else if (scenes) {
        draw_scene_mode(&k, snapshot, code);
    } else {
        draw_stomp_mode(&k, snapshot, code, theme);
    }
    draw_chain_lights(&k, snapshot, patch ? 77 : 48, theme);
    if (snapshot->expression_active) draw_pedal(&k, 5, 12, patch ? 19 : 17, &snapshot->expression_pedal, k.bg, theme);
    if (snapshot->drum_enabled) {
        static const uint8_t bars[4] = {6u, 13u, 9u, 11u};
        for (int i = 0; i < 4; ++i)
            gp100_blend_rect(canvas, 139 + i * 4, (patch ? 29 : 27) - bars[i], 3, bars[i], gp100_kit_ink(&k, GP100_UI_MODE_DRUM_COLOR), 255u);
    }
    draw_controls(&k, snapshot);

    if (snapshot->save_notice) {
        char saved[24] = "to ";
        char playing[24] = "Playing ";
        const bool copy = snapshot->save_destination != snapshot->logical_preset;
        if (!gp100_play_screen_patch_code(snapshot->save_destination, saved + 3)) return false;
        memcpy(playing + 8, code, sizeof(code));
        draw_notice(&k, snapshot->save_failed ? GP100_UI_DANGER : GP100_UI_SUCCESS, snapshot->save_failed ? "Save failed" : "Saved",
                    copy ? saved : saved + 3, copy ? playing : NULL);
    }
    if (snapshot->lock_notice) {
        draw_notice(&k, GP100_UI_DANGER, "Locked", "Hold PARA to unlock", "Footswitches still work");
        return true;
    }
    if (snapshot->tap_mode && !snapshot->save_notice && !snapshot->usb_notice) {
        draw_notice(&k, snapshot->tap_flash ? GP100_UI_DANGER : GP100_UI_ACCENT, "Tap tempo", "Tap a footswitch", "Hold it to leave");
    }
    if (snapshot->usb_notice) {
        char count[] = "1 effect is off\0       ";
        if (snapshot->usb_shed > 1u) {
            count[0] = (char)('0' + (snapshot->usb_shed > 9u ? 9u : snapshot->usb_shed));
            memcpy(&count[1], " effects are off", sizeof(" effects are off"));
        }
        draw_notice(&k, GP100_UI_DANGER, "USB audio", count, "Back when audio stops");
    }
    if (snapshot->output_notice) {
        draw_notice(&k, GP100_UI_ACCENT, snapshot->phones ? "Phones" : "Jacks", "Own volume and EQ", "Hold EXIT to switch");
    }
    return snapshot->usb_notice || snapshot->tap_mode || !snapshot->unsaved_warning ||
           gp100_play_screen_draw_unsaved_warning(canvas);
}
