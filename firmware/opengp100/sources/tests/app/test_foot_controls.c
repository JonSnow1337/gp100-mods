/* What a foot switches besides the effects: a knob to a second value (#48), effects on a MIDI switch (#58), and the
 * expression links of a chain that gets shorter. */
#include "app/firmware_runtime.h"
#include "audio/effects/cab/cabinet_shape.h"
#include "protocol/midi/midi_cc_runtime.h"
#include "storage/patch_chain.h"
#include "ui/screens/patch_editor.h"

#include <assert.h>
#include <string.h>

#define MINUS GP100_BUTTON_FOOTSWITCH_MINUS
#define PLUS GP100_BUTTON_FOOTSWITCH_PLUS
#define FIRST 20.0f
#define SECOND 70.0f

static gp100_preset_record_t s_stored;
static gp100_firmware_runtime_t s_runtime;
static gp100_firmware_runtime_result_t s_event;
static int32_t s_looper[128];

static bool load_patch(void *context, uint16_t index, gp100_preset_record_t *preset)
{
    (void)context;
    *preset = s_stored;
    return index < 2u;
}

static void dispatch(uint32_t code)
{
    const gp100_event_t event = {.code = code};
    assert(gp100_firmware_runtime_handle_event(&s_runtime, &event, load_patch, NULL, &s_event));
}

static void button(uint8_t control, gp100_button_action_t action)
{
    dispatch(gp100_button_event_code(control, action));
}

static void turn(uint8_t control, bool forward)
{
    dispatch(gp100_encoder_event_code(control, forward, 1u));
}

static void stomp(uint8_t control)
{
    button(control, GP100_BUTTON_PRESS);
    button(control, GP100_BUTTON_RELEASE);
}

static void start(gp100_footswitch_mode_t mode)
{
    gp100_settings_record_t settings;
    assert(gp100_make_development_settings(&settings));
    assert(gp100_settings_set_i16(&settings, GP100_SETTINGS_FOOTSWITCH_MODE, (int16_t)mode));
    gp100_settings_update_crc(&settings);
    memset(&s_runtime, 0, sizeof(s_runtime));
    assert(gp100_firmware_runtime_init(&s_runtime, 0u, &s_stored, &settings, s_looper, 128u, 0u, 239u));
}

static void chain(gp100_preset_record_t *preset, size_t effects)
{
    assert(gp100_make_development_preset(preset, "Foot"));
    gp100_patch_init(preset);
    for (size_t i = 0u; i < effects; ++i) {
        assert(gp100_patch_insert(preset, i, GP100_EFFECT_PRE_FX, 1u) == GP100_PATCH_OK);
    }
}

static gp100_patch_block_t at(const gp100_preset_record_t *preset, size_t position)
{
    gp100_patch_block_t block;
    assert(gp100_patch_block_at(preset, position, &block));
    return block;
}

static size_t slot_of(const gp100_patch_block_t *block, uint8_t parameter)
{
    gp100_parameter_rule_t rule;
    assert(gp100_effect_parameter_rule(block->family, block->algorithm, parameter, block->parameters, &rule));
    return rule.storage_slot;
}

static float knob(const gp100_preset_record_t *preset, size_t position, uint8_t parameter)
{
    const gp100_patch_block_t block = at(preset, position);
    return block.parameters[slot_of(&block, parameter)];
}

static void set_knob(gp100_preset_record_t *preset, size_t position, uint8_t parameter, float value)
{
    gp100_patch_block_t block = at(preset, position);
    block.parameters[slot_of(&block, parameter)] = value;
    assert(gp100_patch_update(preset, &block));
}

static float playing(size_t position, uint8_t parameter)
{
    const gp100_patch_block_t block = at(&s_runtime.preset, position);
    return s_runtime.effects.slots[block.id].parameters[slot_of(&block, parameter)];
}

static unsigned places(const gp100_preset_record_t *preset)
{
    unsigned used = 0u;
    for (size_t i = 0u; i < GP100_PATCH_KNOB_SWITCHES; ++i) {
        used += gp100_patch_knob_switch_at(preset, i, NULL, NULL);
    }
    return used;
}

static bool put(gp100_preset_record_t *preset, size_t position, uint8_t parameter, uint8_t footswitch, float second)
{
    return gp100_patch_knob_switch_set(preset, at(preset, position).id, parameter, footswitch, second);
}

/* Two effects, a knob of each on - and +, one more on -; the first effect is also switched by -. */
static void knob_preset(void)
{
    chain(&s_stored, 2u);
    set_knob(&s_stored, 0u, 0u, FIRST);
    set_knob(&s_stored, 0u, 1u, FIRST);
    set_knob(&s_stored, 1u, 0u, FIRST);
    assert(put(&s_stored, 0u, 0u, 0u, SECOND));
    assert(put(&s_stored, 1u, 0u, 1u, SECOND));
    assert(put(&s_stored, 0u, 1u, 0u, 80.0f));
    gp100_patch_block_t block = at(&s_stored, 0u);
    block.footswitches = 1u;
    assert(gp100_patch_update(&s_stored, &block));
}

static void test_stomp_press_and_back(void)
{
    knob_preset();
    const gp100_preset_record_t stored = s_stored;
    start(GP100_FOOTSWITCH_MODE_STOMP);
    assert(playing(0u, 0u) == FIRST);                       /* placing a knob does not move it */

    stomp(MINUS);
    assert(playing(0u, 0u) == SECOND && playing(0u, 1u) == 80.0f && playing(1u, 0u) == FIRST);
    assert(!at(&s_runtime.preset, 0u).enabled);             /* the same press switches the effect */
    assert(gp100_patch_knob_switch_state(&s_runtime.preset) == 1u && !s_runtime.preset_modified);
    stomp(PLUS);
    assert(playing(1u, 0u) == SECOND && gp100_patch_knob_switch_state(&s_runtime.preset) == 3u);
    stomp(MINUS);
    stomp(PLUS);
    assert(playing(0u, 0u) == FIRST && playing(0u, 1u) == FIRST && playing(1u, 0u) == FIRST);
    assert(memcmp(&s_runtime.preset, &stored, sizeof(stored)) == 0 && !s_runtime.preset_modified);
    assert(gp100_patch_validate(&s_runtime.preset));
}

static void test_momentary_while_held(void)
{
    knob_preset();
    start(GP100_FOOTSWITCH_MODE_MOMENTARY);
    button(PLUS, GP100_BUTTON_PRESS);
    assert(playing(1u, 0u) == SECOND);
    button(PLUS, GP100_BUTTON_HOLD);
    button(PLUS, GP100_BUTTON_RELEASE);
    assert(playing(1u, 0u) == FIRST && gp100_patch_knob_switch_state(&s_runtime.preset) == 0u);
    stomp(PLUS);                                            /* a tap stays */
    assert(playing(1u, 0u) == SECOND && !s_runtime.preset_modified);
}

static void test_patch_mode_leaves_knobs_alone(void)
{
    knob_preset();
    start(GP100_FOOTSWITCH_MODE_PATCH);
    button(PLUS, GP100_BUTTON_PRESS);
    assert(playing(1u, 0u) == FIRST && gp100_patch_knob_switch_state(&s_runtime.preset) == 0u);
}

static void test_saving_while_pressed(void)
{
    knob_preset();
    start(GP100_FOOTSWITCH_MODE_STOMP);
    stomp(PLUS);
    button(GP100_BUTTON_SAVE, GP100_BUTTON_RELEASE);
    button(GP100_BUTTON_SAVE, GP100_BUTTON_RELEASE);
    assert(s_event.live.save_record_ready);
    /* The application stores it like this (application.c). */
    gp100_preset_record_t stored = s_event.live.save_record;
    (void)gp100_patch_knob_switch_set_state(&stored, 0u);
    assert(gp100_patch_validate(&stored) && knob(&stored, 1u, 0u) == FIRST);
    assert(gp100_patch_knob_switch_state(&stored) == 0u && places(&stored) == 3u);
    gp100_firmware_runtime_mark_preset_saved(&s_runtime, s_event.live.save_flash_address, &stored);
    assert(playing(1u, 0u) == SECOND && knob(&s_runtime.preset, 1u, 0u) == SECOND);
    assert(gp100_patch_knob_switch_state(&s_runtime.preset) == 2u && !s_runtime.preset_modified);
    stomp(PLUS);
    assert(playing(1u, 0u) == FIRST && memcmp(&s_runtime.preset, &stored, sizeof(stored)) == 0);
}

static void test_places_and_bad_values(void)
{
    gp100_preset_record_t preset;
    chain(&preset, 3u);
    const gp100_preset_record_t empty = preset;
    gp100_patch_knob_switch_t got;
    assert(!gp100_patch_knob_switch_set(&preset, 9u, 0u, 0u, SECOND));              /* no such effect */
    assert(!put(&preset, 0u, 200u, 0u, SECOND));                                    /* no such knob */
    assert(!put(&preset, 0u, 0u, 2u, SECOND));                                      /* no such footswitch */
    assert(!put(&preset, 0u, 0u, 0u, 1000.0f) && !put(&preset, 0u, 0u, 0u, -1000.0f));
    assert(memcmp(&preset, &empty, sizeof(empty)) == 0);

    assert(put(&preset, 0u, 0u, 0u, SECOND) && put(&preset, 0u, 1u, 1u, SECOND));
    assert(put(&preset, 1u, 0u, 0u, SECOND) && put(&preset, 2u, 0u, 1u, SECOND));
    assert(places(&preset) == GP100_PATCH_KNOB_SWITCHES && gp100_patch_validate(&preset));
    const gp100_preset_record_t full = preset;
    assert(!put(&preset, 2u, 1u, 0u, SECOND) && memcmp(&preset, &full, sizeof(full)) == 0);
    assert(put(&preset, 0u, 0u, 1u, 30.0f) && places(&preset) == 4u);              /* a knob that is on one changes */
    assert(gp100_patch_knob_switch_at(&preset, gp100_patch_knob_switch_find(&preset, at(&preset, 0u).id, 0u), &got, NULL));
    assert(got.footswitch == 1u && got.other == 30.0f && !got.active);
    assert(gp100_patch_knob_switch_remove(&preset, at(&preset, 0u).id, 0u) && places(&preset) == 3u);
    assert(!gp100_patch_knob_switch_remove(&preset, at(&preset, 0u).id, 0u));
    assert(put(&preset, 2u, 1u, 0u, SECOND) && places(&preset) == 4u);
    gp100_patch_init(&preset);                                                      /* Clear preset */
    assert(places(&preset) == 0u);
}

/* While the second value plays, a new one is heard at once, and taking the knob off brings the first one back. */
static void test_changing_while_pressed(void)
{
    gp100_preset_record_t preset;
    chain(&preset, 1u);
    set_knob(&preset, 0u, 0u, FIRST);
    assert(put(&preset, 0u, 0u, 0u, SECOND));
    assert(gp100_patch_toggle_footswitch(&preset, 0u) && knob(&preset, 0u, 0u) == SECOND);
    assert(put(&preset, 0u, 0u, 0u, 30.0f) && knob(&preset, 0u, 0u) == 30.0f);
    gp100_preset_record_t released = preset;
    assert(gp100_patch_toggle_footswitch(&released, 0u) && knob(&released, 0u, 0u) == FIRST);
    assert(gp100_patch_knob_switch_remove(&preset, at(&preset, 0u).id, 0u) && knob(&preset, 0u, 0u) == FIRST);
}

/* Presets from before: whatever their bytes hold where the places are now, there are none. */
static void test_older_preset(void)
{
    gp100_preset_record_t preset;
    chain(&preset, 2u);
    memset(&preset.bytes[0x286], 0xa1, 24u);                /* Valeton's expression targets */
    gp100_preset_update_crc(&preset);
    assert(places(&preset) == 0u && gp100_patch_knob_switch_state(&preset) == 0u);
    const gp100_preset_record_t before = preset;
    assert(!gp100_patch_toggle_footswitch(&preset, 0u) && memcmp(&preset, &before, sizeof(before)) == 0);
    assert(put(&preset, 0u, 0u, 1u, SECOND));
    assert(places(&preset) == 1u && memcmp(&preset.bytes[0x2a6], "FKS1", 4u) == 0);
}

static void test_the_pedal_and_a_footswitch_push_each_other_out(void)
{
    gp100_preset_record_t preset;
    chain(&preset, 1u);
    set_knob(&preset, 0u, 0u, FIRST);
    const uint8_t id = at(&preset, 0u).id;
    const gp100_patch_expression_t link = {.block_id = id, .parameter = 0u, .heel = 0.0f, .toe = 90.0f};
    assert(gp100_patch_expression_set(&preset, &link) && put(&preset, 0u, 0u, 1u, SECOND));
    assert(!gp100_patch_expression_get(&preset, NULL, NULL) && places(&preset) == 1u);
    assert(gp100_patch_toggle_footswitch(&preset, 1u));
    assert(gp100_patch_expression_set(&preset, &link) && places(&preset) == 0u);
    assert(knob(&preset, 0u, 0u) == FIRST && gp100_patch_expression_get(&preset, NULL, NULL));
}

static void test_edits_of_the_chain(void)
{
    gp100_preset_record_t preset;
    gp100_patch_knob_switch_t got;
    gp100_patch_block_t block;
    chain(&preset, 9u);                                     /* packed */
    for (size_t i = 0u; i < 9u; ++i) {
        set_knob(&preset, i, 0u, (float)(10u + i));
    }
    assert(put(&preset, 2u, 0u, 0u, 52.0f) && put(&preset, 5u, 0u, 1u, 55.0f));
    assert(gp100_patch_remove(&preset, 0u) && gp100_patch_count(&preset) == 8u);    /* 9 -> 8: new ids */
    assert(places(&preset) == 2u && gp100_patch_validate(&preset));
    for (size_t i = 0u; i < GP100_PATCH_KNOB_SWITCHES; ++i) {
        if (gp100_patch_knob_switch_at(&preset, i, &got, &block)) {
            assert(block.parameters[slot_of(&block, got.parameter)] == got.other - 40.0f);
        }
    }
    assert(gp100_patch_insert(&preset, 0u, GP100_EFFECT_PRE_FX, 1u) == GP100_PATCH_OK);  /* 8 -> 9 */
    assert(gp100_patch_move(&preset, 2u, 8u));
    assert(places(&preset) == 2u);
    for (size_t i = 0u; i < GP100_PATCH_KNOB_SWITCHES; ++i) {
        if (gp100_patch_knob_switch_at(&preset, i, &got, &block)) {
            assert(block.parameters[slot_of(&block, got.parameter)] == got.other - 40.0f);
        }
    }
    /* In the packed form a press writes the knob too. */
    assert(gp100_patch_toggle_footswitch(&preset, 0u) && knob(&preset, 8u, 0u) == 52.0f);
    assert(gp100_patch_toggle_footswitch(&preset, 0u) && knob(&preset, 8u, 0u) == 12.0f);
    /* The effect goes or becomes another one: its knob leaves the footswitch. */
    assert(gp100_patch_remove(&preset, 8u) && places(&preset) == 1u);
    size_t position = 0u;
    assert(gp100_patch_knob_switch_at(&preset, 0u, NULL, &block) || gp100_patch_knob_switch_at(&preset, 1u, NULL, &block));
    while (at(&preset, position).id != block.id) {
        ++position;
    }
    assert(gp100_patch_replace(&preset, position, GP100_EFFECT_PRE_FX, 0u) == GP100_PATCH_OK);
    assert(places(&preset) == 0u);
}

/* A Sync knob restarts others, "Cab 2" loads a cabinet: neither goes on a footswitch. */
static void test_knobs_that_may_not(void)
{
    gp100_preset_record_t preset;
    bool sync_tried = false;
    for (unsigned family = 0u; family < GP100_EFFECT_FAMILY_COUNT && !sync_tried; ++family) {
        for (size_t algorithm = 0u; algorithm < 64u && !sync_tried; ++algorithm) {
            const unsigned sync = gp100_effect_tempo_sync_selector_slots((gp100_effect_family_t)family, algorithm);
            chain(&preset, 0u);
            if (sync == 0u || gp100_patch_insert(&preset, 0u, (gp100_effect_family_t)family, algorithm) != GP100_PATCH_OK) {
                continue;
            }
            const gp100_patch_block_t block = at(&preset, 0u);
            for (size_t p = 0u; p < gp100_effect_parameter_count(block.family, block.algorithm); ++p) {
                if ((sync >> slot_of(&block, (uint8_t)p) & 1u) != 0u) {
                    assert(!gp100_patch_knob_switch_allowed(&block, (uint8_t)p));
                    assert(!put(&preset, 0u, (uint8_t)p, 0u, 0.0f));
                    sync_tried = true;
                }
            }
        }
    }
    assert(sync_tried);
    chain(&preset, 0u);
    assert(gp100_patch_insert(&preset, 0u, GP100_EFFECT_CABINET, 0u) == GP100_PATCH_OK);
    const gp100_patch_block_t cabinet = at(&preset, 0u);
    assert(!gp100_patch_knob_switch_allowed(&cabinet, GP100_CABINET_SECOND));
}

/* A cabinet's knob at 0 costs nothing, but a footswitch that brings it up does. */
static void test_cabinet_is_charged(void)
{
    gp100_preset_record_t preset;
    size_t lines = 0u;
    const gp100_patch_cabinet_cost_t *costs = gp100_patch_cabinet_costs(&lines);
    size_t slot = 0u;
    assert(lines != 0u);
    while ((costs[0].slots >> slot & 1u) == 0u) {
        ++slot;
    }
    chain(&preset, 0u);
    assert(gp100_patch_insert(&preset, 0u, GP100_EFFECT_CABINET, 0u) == GP100_PATCH_OK);
    const unsigned before = gp100_patch_chain_cpu(&preset);
    const uint8_t parameter = (uint8_t)(slot - 1u);
    gp100_parameter_rule_t rule;
    const gp100_patch_block_t cabinet = at(&preset, 0u);
    assert(gp100_effect_parameter_rule(cabinet.family, cabinet.algorithm, parameter, cabinet.parameters, &rule));
    assert(put(&preset, 0u, parameter, 0u, rule.maximum));
    assert(gp100_patch_chain_cpu(&preset) == before + costs[0].cost);
}

/* A packed preset too full for exact values: they are rounded, a press and a release still work. */
static void test_press_in_a_full_preset(void)
{
    gp100_preset_record_t preset;
    assert(gp100_patch_set_budgets(200u, 200u));
    chain(&preset, 0u);
    for (size_t i = 0u; i < 9u; ++i) {                      /* Rotary: ten knobs, the biggest block */
        assert(gp100_patch_insert(&preset, i, GP100_EFFECT_MODULATION, 12u) == GP100_PATCH_OK);
    }
    set_knob(&preset, 0u, 1u, 20.0f);
    assert(put(&preset, 0u, 1u, 0u, 30.5f));
    for (size_t i = gp100_patch_count(&preset); i-- > 0u;) {
        for (uint8_t p = 1u; p < 10u; ++p) {
            gp100_patch_block_t block = at(&preset, i);
            if (i == 0u && p == 1u) {
                continue;
            }
            block.parameters[slot_of(&block, p)] = 10.0f + 1.0f / 3.0f;       /* six bytes when exact */
            assert(gp100_patch_update(&preset, &block));
        }
    }
    assert(gp100_patch_toggle_footswitch(&preset, 0u) && knob(&preset, 0u, 1u) == 30.5f);
    assert(gp100_patch_validate_stored(&preset) && places(&preset) == 1u && gp100_patch_count(&preset) == 9u);
    assert(gp100_patch_toggle_footswitch(&preset, 0u) && knob(&preset, 0u, 1u) == 20.0f);
    assert(gp100_patch_validate_stored(&preset) && places(&preset) == 1u && gp100_patch_count(&preset) == 9u);
    assert(gp100_patch_set_budgets(76u, 70u));
}

/* Signal Chain > EDIT > "Knob on -/+". */
static void open_menu(void)
{
    button(GP100_BUTTON_EDIT, GP100_BUTTON_RELEASE);
    button(GP100_BUTTON_PARA, GP100_BUTTON_HOLD);
    button(GP100_BUTTON_PARA, GP100_BUTTON_RELEASE);
}

static void open_knob_screen(void)
{
    gp100_patch_editor_t *editor = &s_runtime.ui.patch_editor;
    button(GP100_BUTTON_EDIT, GP100_BUTTON_RELEASE);
    for (unsigned i = 0u; i < 8u && editor->action != GP100_PATCH_ACTION_KNOB_SWITCH; ++i) {
        turn(GP100_ENCODER_PARA, true);
    }
    assert(editor->action == GP100_PATCH_ACTION_KNOB_SWITCH);
    button(GP100_BUTTON_PARA, GP100_BUTTON_RELEASE);
    assert(editor->picker == GP100_PATCH_PICK_KNOB_SWITCH);
}

static void test_on_the_pedal(void)
{
    chain(&s_stored, 1u);
    set_knob(&s_stored, 0u, 0u, FIRST);
    start(GP100_FOOTSWITCH_MODE_STOMP);
    gp100_patch_editor_t *editor = &s_runtime.ui.patch_editor;
    const gp100_preset_record_t original = s_runtime.preset;
    open_menu();

    open_knob_screen();
    turn(GP100_ENCODER_QUICK_1, true);                      /* the first knob */
    turn(GP100_ENCODER_QUICK_3, true);                      /* the second value */
    button(GP100_BUTTON_EXIT, GP100_BUTTON_RELEASE);
    assert(memcmp(&s_runtime.preset, &original, sizeof(original)) == 0 && !s_runtime.preset_modified);

    open_knob_screen();
    turn(GP100_ENCODER_QUICK_1, true);
    turn(GP100_ENCODER_QUICK_3, true);
    button(GP100_BUTTON_PARA, GP100_BUTTON_RELEASE);
    gp100_patch_knob_switch_t got;
    assert(gp100_patch_knob_switch_at(&s_runtime.preset, 0u, &got, NULL));
    assert(got.parameter == 0u && got.footswitch == 1u && got.other == FIRST + 1.0f);
    assert(s_runtime.preset_modified && knob(&s_runtime.preset, 0u, 0u) == FIRST);
    assert(editor->result != GP100_PATCH_SWITCHED_TWICE);

    gp100_patch_block_t block = at(&s_runtime.preset, 0u);  /* - also switches the effect: a warning */
    block.footswitches = 1u;
    assert(gp100_patch_update(&s_runtime.preset, &block));
    open_knob_screen();
    turn(GP100_ENCODER_QUICK_2, false);
    button(GP100_BUTTON_PARA, GP100_BUTTON_RELEASE);
    assert(editor->result == GP100_PATCH_SWITCHED_TWICE);
    assert(gp100_patch_knob_switch_at(&s_runtime.preset, 0u, &got, NULL) && got.footswitch == 0u);
    assert(places(&s_runtime.preset) == 1u && at(&s_runtime.preset, 0u).footswitches == 1u);

    open_knob_screen();                                     /* None takes it off again */
    for (unsigned i = 0u; i < 8u && editor->knob_switch.parameter != 0xffu; ++i) {
        turn(GP100_ENCODER_QUICK_1, false);
    }
    button(GP100_BUTTON_PARA, GP100_BUTTON_RELEASE);
    assert(places(&s_runtime.preset) == 0u);
}

static void test_fifth_knob_on_the_pedal(void)
{
    chain(&s_stored, 3u);
    assert(put(&s_stored, 1u, 0u, 0u, SECOND) && put(&s_stored, 1u, 1u, 1u, SECOND));
    assert(put(&s_stored, 2u, 0u, 0u, SECOND) && put(&s_stored, 2u, 1u, 1u, SECOND));
    start(GP100_FOOTSWITCH_MODE_STOMP);
    open_menu();
    open_knob_screen();
    turn(GP100_ENCODER_QUICK_1, true);
    button(GP100_BUTTON_PARA, GP100_BUTTON_RELEASE);
    assert(s_runtime.ui.patch_editor.result == GP100_PATCH_KNOB_SWITCH_FULL);
    assert(places(&s_runtime.preset) == 4u && !s_runtime.preset_modified);
}

/* MIDI switches */

static void on_switch(gp100_preset_record_t *preset, size_t position, unsigned midi_switch)
{
    assert(gp100_patch_set_midi_switch(preset, at(preset, position).id, midi_switch));
}

static unsigned switch_of(const gp100_preset_record_t *preset, size_t position)
{
    return gp100_patch_midi_switch(preset, at(preset, position).id);
}

static void test_midi_switch_values(void)
{
    gp100_preset_record_t preset;
    chain(&preset, 3u);
    for (size_t i = 0u; i < 3u; ++i) {
        assert(switch_of(&preset, i) == 0u);                /* as in every older preset */
    }
    const gp100_preset_record_t none = preset;
    assert(!gp100_patch_apply_midi_switch(&preset, 1u, false) && !gp100_patch_apply_midi_switch(&preset, 0u, false));
    assert(!gp100_patch_apply_midi_switch(&preset, 16u, false));
    assert(!gp100_patch_set_midi_switch(&preset, at(&preset, 0u).id, 16u));
    assert(!gp100_patch_set_midi_switch(&preset, 7u, 1u) && !gp100_patch_set_midi_switch(&preset, 32u, 1u));
    assert(memcmp(&preset, &none, sizeof(none)) == 0);
    on_switch(&preset, 0u, 15u);
    on_switch(&preset, 1u, 1u);
    on_switch(&preset, 2u, 15u);
    assert(gp100_patch_validate(&preset));
    assert(gp100_patch_apply_midi_switch(&preset, 15u, false));
    assert(!at(&preset, 0u).enabled && at(&preset, 1u).enabled && !at(&preset, 2u).enabled);
    assert(!gp100_patch_apply_midi_switch(&preset, 15u, false));                   /* already off */
    on_switch(&preset, 0u, 0u);
    assert(switch_of(&preset, 0u) == 0u && switch_of(&preset, 2u) == 15u);
}

static void test_midi_switch_follows_its_effect(void)
{
    gp100_preset_record_t preset;
    chain(&preset, 8u);
    for (size_t i = 0u; i < 8u; ++i) {
        set_knob(&preset, i, 0u, (float)(10u + i));
        on_switch(&preset, i, (unsigned)i + 1u);
    }
#define FOLLOWS() do { for (size_t i = 0u; i < gp100_patch_count(&preset); ++i) { \
        assert(switch_of(&preset, i) == (knob(&preset, i, 0u) >= 10.0f && knob(&preset, i, 0u) < 18.0f \
               ? (unsigned)knob(&preset, i, 0u) - 9u : 0u)); } } while (0)
    assert(gp100_patch_insert(&preset, 3u, GP100_EFFECT_PRE_FX, 1u) == GP100_PATCH_OK);    /* 8 -> 9 */
    set_knob(&preset, 3u, 0u, 50.0f);
    FOLLOWS();
    assert(gp100_patch_move(&preset, 0u, 8u));
    FOLLOWS();
    assert(gp100_patch_remove(&preset, 0u) && gp100_patch_count(&preset) == 8u);           /* 9 -> 8: new ids */
    FOLLOWS();
    assert(gp100_patch_remove(&preset, 0u));
    assert(gp100_patch_insert(&preset, 0u, GP100_EFFECT_PRE_FX, 1u) == GP100_PATCH_OK);    /* a freed id */
    set_knob(&preset, 0u, 0u, 60.0f);
    FOLLOWS();                                                                             /* the new one has none */
    const unsigned kept = switch_of(&preset, 2u);
    assert(gp100_patch_replace(&preset, 2u, GP100_EFFECT_PRE_FX, 0u) == GP100_PATCH_OK);
    assert(switch_of(&preset, 2u) == kept);                 /* another effect in its place stays switched */
#undef FOLLOWS
}

static void test_midi_cc_switches(void)
{
    chain(&s_stored, 3u);
    on_switch(&s_stored, 0u, 2u);
    on_switch(&s_stored, 2u, 2u);
    start(GP100_FOOTSWITCH_MODE_PATCH);
    static gp100_rhythm_settings_t rhythm;
    assert(gp100_rhythm_settings_from_record(&s_runtime.settings, false, &rhythm));
    gp100_midi_cc_runtime_t midi = {
        .ui = &s_runtime.ui, .preset = &s_runtime.preset, .settings = &s_runtime.settings,
        .looper = &s_runtime.looper, .effects = &s_runtime.effects, .rhythm = &rhythm
    };
    gp100_midi_cc_apply_result_t result;
    assert(gp100_midi_cc_decode_and_apply(103u, 127u, &midi, &result));      /* switch 2 off */
    assert(!at(&s_runtime.preset, 0u).enabled && at(&s_runtime.preset, 1u).enabled && !at(&s_runtime.preset, 2u).enabled);
    assert(!s_runtime.effects.slots[at(&s_runtime.preset, 2u).id].enabled);
    assert((result.ui_updates & GP100_UI_UPDATE_PRESET) != 0u && result.performance);   /* not an unsaved edit */
    assert(gp100_midi_cc_decode_and_apply(103u, 0u, &midi, &result));        /* and on */
    assert(at(&s_runtime.preset, 0u).enabled && s_runtime.effects.slots[at(&s_runtime.preset, 2u).id].enabled);
    assert(gp100_midi_cc_decode_and_apply(116u, 127u, &midi, &result));      /* the last switch: nothing is on it */
    assert(result.ui_updates == 0u && at(&s_runtime.preset, 1u).enabled);
    gp100_midi_cc_action_t action;
    assert(!gp100_midi_cc_decode(117u, 127u, &action) || action.target != GP100_MIDI_CC_PATCH_SWITCH);
    assert(!gp100_midi_cc_decode(101u, 127u, &action) || action.target != GP100_MIDI_CC_PATCH_SWITCH);
}

/* Expression links of a preset that goes from 9 effects to 8: every effect gets a new id there. */
static void expect_links(const gp100_preset_record_t *preset, const float *marks, size_t count)
{
    gp100_patch_expression_t link;
    gp100_patch_block_t block;
    for (size_t i = 0u; i < count; ++i) {
        assert(gp100_patch_expression_at(preset, i, &link, &block));
        assert(block.parameters[slot_of(&block, 2u)] == marks[i]);
        assert(link.heel == (float)i && link.toe == 90.0f - (float)i);
    }
    assert(count == GP100_PATCH_EXPRESSION_LINKS || !gp100_patch_expression_at(preset, count, NULL, NULL));
}

static void test_links_from_nine_to_eight(void)
{
    static const struct { size_t position[3]; uint8_t parameter[3]; } cases[] = {
        {{2u, 4u, 6u}, {0u, 0u, 0u}},
        {{8u, 3u, 5u}, {1u, 0u, 1u}},
        {{5u, 5u, 7u}, {0u, 1u, 0u}},          /* two links on one effect */
    };
    for (size_t c = 0u; c < 3u; ++c) {
        for (size_t toe = 0u; toe < 3u; ++toe) {
            gp100_preset_record_t preset;
            float marks[3];
            chain(&preset, 9u);
            for (size_t i = 0u; i < 9u; ++i) {
                set_knob(&preset, i, 2u, (float)(10u + i));
            }
            for (size_t i = 0u; i < 3u; ++i) {
                const gp100_patch_expression_t link = {
                    .block_id = at(&preset, cases[c].position[i]).id, .parameter = cases[c].parameter[i],
                    .heel = (float)i, .toe = 90.0f - (float)i
                };
                assert(gp100_patch_expression_set_at(&preset, i, &link));
                marks[i] = (float)(10u + cases[c].position[i]);
            }
            gp100_patch_block_t switched = at(&preset, cases[c].position[toe]);
            switched.footswitches = GP100_PATCH_FOOTSWITCH_EXP;
            assert(gp100_patch_update(&preset, &switched));

            gp100_preset_record_t shorter = preset;
            assert(gp100_patch_remove(&shorter, 0u) && gp100_patch_count(&shorter) == 8u);
            assert(gp100_patch_validate(&shorter));
            expect_links(&shorter, marks, 3u);
            for (size_t i = 0u; i < 8u; ++i) {
                assert((at(&shorter, i).footswitches == GP100_PATCH_FOOTSWITCH_EXP) ==
                       (knob(&shorter, i, 2u) == marks[toe]));
            }
        }
    }
    /* Removing an effect that has a link: the others stay on theirs. */
    gp100_preset_record_t preset;
    chain(&preset, 9u);
    for (size_t i = 0u; i < 9u; ++i) {
        set_knob(&preset, i, 2u, (float)(10u + i));
    }
    for (size_t i = 0u; i < 3u; ++i) {
        const gp100_patch_expression_t link = {
            .block_id = at(&preset, 2u * i + 2u).id, .parameter = 0u, .heel = (float)i, .toe = 90.0f - (float)i
        };
        assert(gp100_patch_expression_set_at(&preset, i, &link));
    }
    assert(gp100_patch_remove(&preset, 2u));
    gp100_patch_expression_t link;
    gp100_patch_block_t block;
    assert(gp100_patch_expression_at(&preset, 0u, &link, &block) && block.parameters[slot_of(&block, 2u)] == 14.0f);
    assert(gp100_patch_expression_at(&preset, 1u, &link, &block) && block.parameters[slot_of(&block, 2u)] == 16.0f);
    assert(!gp100_patch_expression_at(&preset, 2u, NULL, NULL));
}

int main(void)
{
    test_stomp_press_and_back();
    test_momentary_while_held();
    test_patch_mode_leaves_knobs_alone();
    test_saving_while_pressed();
    test_places_and_bad_values();
    test_changing_while_pressed();
    test_older_preset();
    test_the_pedal_and_a_footswitch_push_each_other_out();
    test_edits_of_the_chain();
    test_knobs_that_may_not();
    test_cabinet_is_charged();
    test_press_in_a_full_preset();
    test_on_the_pedal();
    test_fifth_knob_on_the_pedal();
    test_midi_switch_values();
    test_midi_switch_follows_its_effect();
    test_midi_cc_switches();
    test_links_from_nine_to_eight();
    return 0;
}
