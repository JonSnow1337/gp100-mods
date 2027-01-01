/* Footswitch mode Momentary (#52): tap = stays switched, hold = switches back on release. */
#include "tests/ui/ui_test.h"
#include "ui/ui_palette.h"
#include "app/firmware_runtime.h"
#include "assets/ui/development_font.h"
#include "ui/firmware_renderer.h"
#include "ui/screens/looper_screen.h"
#include "ui/ui_runtime.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } } while (0)
#define SEND(code) CHECK(send(code))

#define MINUS GP100_BUTTON_FOOTSWITCH_MINUS
#define PLUS GP100_BUTTON_FOOTSWITCH_PLUS
#define PAIR_TUNER UINT32_C(0x40000000)
#define PAIR_LOOPER UINT32_C(0x40030000)

static gp100_ui_runtime_t ui;
static gp100_preset_record_t preset;
static gp100_settings_record_t settings;
static gp100_looper_engine_t looper;
static int32_t looper_storage[1024];
static uint32_t updates;

static bool send(uint32_t code)
{
    const gp100_event_t event = {.code = code};
    return gp100_ui_runtime_handle_event(&ui, &preset, &settings, &looper, &event, &updates);
}

static uint32_t button(gp100_button_id_t index, gp100_button_action_t action)
{
    return gp100_button_event_code(index, action);
}

static bool on(gp100_effect_family_t family)
{
    bool enabled = false;
    return gp100_preset_effect_enabled(&preset, family, &enabled) && enabled;
}

static int16_t mode_setting(void)
{
    int16_t value = -1;
    (void)gp100_settings_get_i16(&settings, GP100_SETTINGS_FOOTSWITCH_MODE, &value);
    return value;
}

/* − has Pre FX, + has Distortion (or nothing); both effects are on. */
static int start(gp100_footswitch_mode_t mode, bool plus_has_effect)
{
    CHECK(gp100_make_development_preset(&preset, "Momentary"));
    CHECK(gp100_make_development_settings(&settings));
    for (size_t footswitch = 0u; footswitch < GP100_STOMP_FOOTSWITCH_COUNT; ++footswitch) {
        for (size_t i = 0u; i < GP100_STOMP_ASSIGNMENTS_PER_FOOTSWITCH; ++i) {
            CHECK(gp100_preset_set_control_assignment(&preset, footswitch, i, UINT16_MAX));
        }
    }
    CHECK(gp100_preset_set_control_assignment(&preset, 0u, 0u, GP100_EFFECT_PRE_FX));
    if (plus_has_effect) {
        CHECK(gp100_preset_set_control_assignment(&preset, 1u, 0u, GP100_EFFECT_DISTORTION));
    }
    CHECK(gp100_preset_set_effect_enabled(&preset, GP100_EFFECT_PRE_FX, true));
    CHECK(gp100_preset_set_effect_enabled(&preset, GP100_EFFECT_DISTORTION, true));
    CHECK(gp100_settings_set_i16(&settings, GP100_SETTINGS_FOOTSWITCH_MODE, (int16_t)mode));
    CHECK(gp100_looper_init(&looper, looper_storage, sizeof(looper_storage) / sizeof(looper_storage[0]),
                            GP100_LOOPER_PRE_EFFECTS, 90u, 80u));
    CHECK(gp100_ui_runtime_init(&ui, GP100_UI_MODE_PLAY, 0u, false, true, &preset, &settings));
    return 0;
}

static int test_tap_stays(void)
{
    CHECK(start(GP100_FOOTSWITCH_MODE_MOMENTARY, true) == 0);
    SEND(button(MINUS, GP100_BUTTON_PRESS));
    CHECK(!on(GP100_EFFECT_PRE_FX) && (updates & GP100_UI_UPDATE_PRESET) != 0u);   /* already on the press */
    SEND(button(MINUS, GP100_BUTTON_RELEASE));
    CHECK(!on(GP100_EFFECT_PRE_FX) && updates == GP100_UI_UPDATE_NONE && ui.logical_preset == 0u);
    SEND(button(MINUS, GP100_BUTTON_DOUBLE_PRESS));                                /* a second tap switches again */
    CHECK(on(GP100_EFFECT_PRE_FX));
    SEND(button(MINUS, GP100_BUTTON_RELEASE));
    CHECK(on(GP100_EFFECT_PRE_FX) && on(GP100_EFFECT_DISTORTION) && ui.mode == GP100_UI_MODE_PLAY);
    return 0;
}

static int test_hold_switches_back(void)
{
    CHECK(start(GP100_FOOTSWITCH_MODE_MOMENTARY, true) == 0);
    SEND(button(PLUS, GP100_BUTTON_PRESS));
    CHECK(!on(GP100_EFFECT_DISTORTION));
    SEND(button(PLUS, GP100_BUTTON_HOLD));
    SEND(button(PLUS, GP100_BUTTON_REPEAT));
    CHECK(!on(GP100_EFFECT_DISTORTION) && mode_setting() == GP100_FOOTSWITCH_MODE_MOMENTARY);
    SEND(button(PLUS, GP100_BUTTON_RELEASE));
    CHECK(on(GP100_EFFECT_DISTORTION) && (updates & GP100_UI_UPDATE_PRESET) != 0u && ui.momentary_state[1] == 0u);
    CHECK(ui.mode == GP100_UI_MODE_PLAY && ui.logical_preset == 0u);
    return 0;
}

static int test_both_footswitches_take_it_back(void)
{
    static const uint32_t pair[] = {PAIR_TUNER, PAIR_LOOPER};
    static const gp100_ui_mode_t screen[] = {GP100_UI_MODE_TUNER, GP100_UI_MODE_LOOPER};

    for (size_t i = 0u; i < 2u; ++i) {
        CHECK(start(GP100_FOOTSWITCH_MODE_MOMENTARY, true) == 0);
        SEND(button(MINUS, GP100_BUTTON_PRESS));
        SEND(button(PLUS, GP100_BUTTON_PRESS));
        CHECK(!on(GP100_EFFECT_PRE_FX) && !on(GP100_EFFECT_DISTORTION));
        SEND(pair[i]);
        CHECK(on(GP100_EFFECT_PRE_FX) && on(GP100_EFFECT_DISTORTION));
        CHECK(ui.mode == screen[i] && ui.momentary_state[0] == 0u && ui.momentary_state[1] == 0u);
        SEND(button(MINUS, GP100_BUTTON_RELEASE));                     /* letting go switches nothing */
        CHECK(on(GP100_EFFECT_PRE_FX) && on(GP100_EFFECT_DISTORTION));
    }
    return 0;
}

static int test_hold_never_leaves_momentary(void)
{
    CHECK(start(GP100_FOOTSWITCH_MODE_MOMENTARY, false) == 0);
    SEND(button(PLUS, GP100_BUTTON_PRESS));
    CHECK((updates & GP100_UI_UPDATE_PRESET) == 0u && ui.momentary_state[1] == 0u);
    SEND(button(PLUS, GP100_BUTTON_HOLD));                     /* a footswitch without effects */
    CHECK(mode_setting() == GP100_FOOTSWITCH_MODE_MOMENTARY && (updates & GP100_UI_UPDATE_SETTINGS) == 0u);
    SEND(button(PLUS, GP100_BUTTON_REPEAT));
    SEND(button(PLUS, GP100_BUTTON_RELEASE));
    CHECK(mode_setting() == GP100_FOOTSWITCH_MODE_MOMENTARY && ui.logical_preset == 0u);
    CHECK(on(GP100_EFFECT_PRE_FX) && on(GP100_EFFECT_DISTORTION) && ui.mode == GP100_UI_MODE_PLAY);

    SEND(button(MINUS, GP100_BUTTON_HOLD));                    /* a hold whose press came before this screen */
    CHECK(mode_setting() == GP100_FOOTSWITCH_MODE_MOMENTARY);

    /* Patch and Stomp still change into each other. */
    CHECK(start(GP100_FOOTSWITCH_MODE_PATCH, false) == 0);
    SEND(button(PLUS, GP100_BUTTON_HOLD));
    CHECK(mode_setting() == GP100_FOOTSWITCH_MODE_STOMP);
    SEND(button(PLUS, GP100_BUTTON_RELEASE));
    SEND(button(PLUS, GP100_BUTTON_HOLD));
    CHECK(mode_setting() == GP100_FOOTSWITCH_MODE_PATCH);
    return 0;
}

static int test_edit_pressed_while_held(void)
{
    CHECK(start(GP100_FOOTSWITCH_MODE_MOMENTARY, true) == 0);
    SEND(button(MINUS, GP100_BUTTON_PRESS));
    SEND(button(MINUS, GP100_BUTTON_HOLD));
    SEND(button(GP100_BUTTON_EDIT, GP100_BUTTON_RELEASE));
    CHECK(ui.mode == GP100_UI_MODE_EDIT && !on(GP100_EFFECT_PRE_FX));
    SEND(button(MINUS, GP100_BUTTON_RELEASE));
    CHECK(on(GP100_EFFECT_PRE_FX) && ui.mode == GP100_UI_MODE_EDIT && ui.logical_preset == 0u);
    return 0;
}

static int test_preset_changed_while_held(void)
{
    CHECK(start(GP100_FOOTSWITCH_MODE_MOMENTARY, true) == 0);
    SEND(button(MINUS, GP100_BUTTON_PRESS));
    SEND(button(MINUS, GP100_BUTTON_HOLD));
    ui.logical_preset = 5u;                       /* from the computer, or MIDI */
    SEND(button(MINUS, GP100_BUTTON_RELEASE));
    CHECK(!on(GP100_EFFECT_PRE_FX) && updates == GP100_UI_UPDATE_NONE && ui.momentary_state[0] == 0u);
    CHECK(ui.logical_preset == 5u);
    return 0;
}

static int test_other_screens_and_tap_tempo(void)
{
    CHECK(start(GP100_FOOTSWITCH_MODE_MOMENTARY, true) == 0);
    ui.tap_tempo_enabled = true;
    SEND(button(MINUS, GP100_BUTTON_PRESS));
    CHECK(on(GP100_EFFECT_PRE_FX) && ui.momentary_state[0] == 0u);

    CHECK(start(GP100_FOOTSWITCH_MODE_MOMENTARY, true) == 0);
    CHECK(gp100_ui_runtime_set_mode(&ui, GP100_UI_MODE_DRUM, &preset, &settings));
    SEND(button(MINUS, GP100_BUTTON_PRESS));
    CHECK(on(GP100_EFFECT_PRE_FX) && ui.momentary_state[0] == 0u);
    return 0;
}

static int test_the_other_two_modes_are_as_before(void)
{
    CHECK(start(GP100_FOOTSWITCH_MODE_STOMP, true) == 0);
    SEND(button(MINUS, GP100_BUTTON_PRESS));
    CHECK(on(GP100_EFFECT_PRE_FX));                              /* Stomp switches on the release */
    SEND(button(MINUS, GP100_BUTTON_RELEASE));
    CHECK(!on(GP100_EFFECT_PRE_FX) && ui.logical_preset == 0u);

    CHECK(start(GP100_FOOTSWITCH_MODE_PATCH, true) == 0);
    SEND(button(PLUS, GP100_BUTTON_PRESS));
    CHECK(on(GP100_EFFECT_DISTORTION) && ui.logical_preset == 0u);
    SEND(button(PLUS, GP100_BUTTON_RELEASE));
    CHECK(on(GP100_EFFECT_DISTORTION) && ui.logical_preset == 1u && (updates & GP100_UI_UPDATE_PRESET_LOAD) != 0u);
    return 0;
}

static int test_global_menu_and_record(void)
{
    static const char *const name[] = {"PATCH", "STOMP", "MOMENTARY", "SCENE"};
    gp100_global_screen_snapshot_t snapshot;

    CHECK(start(GP100_FOOTSWITCH_MODE_PATCH, true) == 0);
    for (int step = 1; step <= 4; ++step) {                      /* stops at Scene */
        (void)gp100_global_adjust_panel_setting(&settings, GP100_GLOBAL_FOOTSWITCH_MODE, 0u, 1u, true);
        CHECK(mode_setting() == (step < 3 ? step : 3));
        CHECK(gp100_global_screen_snapshot_from_settings(&snapshot, &settings, GP100_GLOBAL_FOOTSWITCH_MODE, 0u, "x"));
        CHECK(strcmp(snapshot.controls[1].value, name[mode_setting()]) == 0);
    }
    CHECK(gp100_global_adjust_panel_setting(&settings, GP100_GLOBAL_FOOTSWITCH_MODE, 0u, 1u, false));   /* back from Scene */
    (void)gp100_settings_normalize(&settings, 0u);
    CHECK(mode_setting() == GP100_FOOTSWITCH_MODE_MOMENTARY);    /* kept at start-up */
    for (int step = 1; step >= 0; --step) {
        CHECK(gp100_global_adjust_panel_setting(&settings, GP100_GLOBAL_FOOTSWITCH_MODE, 0u, 1u, false));
        CHECK(mode_setting() == step);
    }
    return 0;
}

static int test_every_screen_draws(void)
{
    static uint16_t pixels[GP100_UI_LOGICAL_WIDTH * GP100_UI_LOGICAL_HEIGHT];
    static const gp100_ui_mode_t screens[] = {
        GP100_UI_MODE_PLAY, GP100_UI_MODE_EDIT, GP100_UI_MODE_CONSTRUCT, GP100_UI_MODE_DRUM,
        GP100_UI_MODE_LOOPER, GP100_UI_MODE_GLOBAL, GP100_UI_MODE_SAVE, GP100_UI_MODE_TUNER,
    };
    const gp100_firmware_render_context_t context = {"development", "Destination", "GP-100", "board", 440, 2048, 0u, NULL};
    const gp100_bitmap_font_t *font = gp100_development_font_5x7();
    static gp100_firmware_runtime_t runtime;
    gp100_firmware_renderer_t renderer;
    gp100_display_canvas_t canvas;

    CHECK(gp100_make_development_preset(&preset, "Momentary"));
    CHECK(gp100_make_development_settings(&settings));
    CHECK(gp100_firmware_runtime_init(&runtime, 0u, &preset, &settings, looper_storage,
                                      sizeof(looper_storage) / sizeof(looper_storage[0]), 0u, 4095u));
    CHECK(start(GP100_FOOTSWITCH_MODE_MOMENTARY, true) == 0);
    runtime.preset = preset;
    runtime.settings = settings;
    CHECK(gp100_firmware_renderer_init_with_fonts(&renderer, gp100_development_font_10x14(), font, font));
    CHECK(gp100_display_canvas_init(&canvas, pixels, GP100_UI_LOGICAL_WIDTH, GP100_UI_LOGICAL_HEIGHT,
                                    GP100_UI_LOGICAL_WIDTH));
    for (size_t i = 0u; i < sizeof(screens) / sizeof(screens[0]); ++i) {
        CHECK(gp100_ui_runtime_set_mode(&runtime.ui, screens[i], &runtime.preset, &runtime.settings));
        if (screens[i] == GP100_UI_MODE_GLOBAL) {
            runtime.ui.global.menu_item = GP100_GLOBAL_FOOTSWITCH_MODE;
        }
        CHECK(gp100_firmware_renderer_render(&renderer, &canvas, &runtime, &context));
    }
    return 0;
}

static int32_t block[GP100_LOOPER_FACTORY_BLOCK_FRAMES * 2u];

/* Plays `level` into the Looper for some blocks; the last output stays in `block`. */
static bool play(int32_t level, int blocks)
{
    gp100_looper_process_result_t result;

    for (int n = 0; n < blocks; ++n) {
        for (size_t i = 0u; i < sizeof(block) / sizeof(block[0]); ++i) block[i] = level;
        if (!gp100_looper_process_factory_block(&looper, block, &result)) return false;
    }
    return true;
}

static gp100_looper_position_t loop_position = GP100_LOOPER_POST_EFFECTS;
static int take_blocks = 100;                                    /* how long the first take is */
static int32_t loop_storage[48000];
static uint32_t undo_memory[GP100_LOOPER_UNDO_WORDS];

/* The Looper, opened with both footswitches, with room for an undo. */
static int open_looper(gp100_footswitch_mode_t mode)
{
    CHECK(start(mode, true) == 0);
    CHECK(gp100_looper_init(&looper, loop_storage, sizeof(loop_storage) / sizeof(loop_storage[0]), loop_position, 99u, 99u));
    CHECK(gp100_looper_set_undo_memory(&looper, undo_memory, GP100_LOOPER_UNDO_WORDS));
    CHECK(gp100_settings_set_i16(&settings, GP100_SETTINGS_LOOPER_DRUMS_OUT, 1));
    CHECK(gp100_settings_set_i16(&settings, GP100_SETTINGS_DRUM_COUNT_IN, 0));
    SEND(PAIR_LOOPER);
    SEND(PAIR_TUNER);                                            /* let go */
    CHECK(ui.mode == GP100_UI_MODE_LOOPER);
    return 0;
}

static int press(gp100_button_id_t footswitch)
{
    SEND(button(footswitch, GP100_BUTTON_PRESS));
    SEND(button(footswitch, GP100_BUTTON_RELEASE));
    return 0;
}

/* A loop with one overdub in it, in the Looper opened with both footswitches. */
static int start_overdubbed_loop(gp100_footswitch_mode_t mode, bool dub_still_runs)
{
    CHECK(open_looper(mode) == 0);
    SEND(button(MINUS, GP100_BUTTON_PRESS));
    SEND(button(MINUS, GP100_BUTTON_RELEASE));
    CHECK(play(1000000, take_blocks) && looper.state == GP100_LOOPER_RECORDING && !gp100_looper_screen_hold_undoes(&looper));
    SEND(button(MINUS, GP100_BUTTON_PRESS));
    SEND(button(MINUS, GP100_BUTTON_RELEASE));
    CHECK(play(0, 150) && looper.state == GP100_LOOPER_PLAYING && !gp100_looper_screen_hold_undoes(&looper));
    SEND(button(MINUS, GP100_BUTTON_PRESS));
    SEND(button(MINUS, GP100_BUTTON_RELEASE));
    CHECK(play(3000000, 250) && looper.state == GP100_LOOPER_OVERDUBBING && gp100_looper_screen_hold_undoes(&looper));
    if (!dub_still_runs) {
        SEND(button(MINUS, GP100_BUTTON_PRESS));
        SEND(button(MINUS, GP100_BUTTON_RELEASE));
        CHECK(play(0, 150) && looper.state == GP100_LOOPER_PLAYING && block[0] > 2500000);
    }
    return 0;
}

static int hold(gp100_button_id_t footswitch)
{
    SEND(button(footswitch, GP100_BUTTON_PRESS));
    SEND(button(footswitch, GP100_BUTTON_HOLD));
    SEND(button(footswitch, GP100_BUTTON_RELEASE));
    return 0;
}

/* The loudest block of one pass through the loop: a single block may fall on the fade where the loop starts again. */
static int32_t loudest(void)
{
    int32_t most = 0;
    for (int n = 0; n < take_blocks; ++n) {
        if (!play(0, 1)) return -1;
        if (block[0] > most) most = block[0];
    }
    return most;
}

static bool only_the_first_take(void)
{
    const int32_t level = loudest();
    return level > 800000 && level < 1200000;
}

#define OVERDUB_HEARD (loudest() > 2500000)
#define FIRST_TAKE_HEARD only_the_first_take()

/* Looper, footswitch +: a tap stops and keeps the overdub, a hold takes it back or brings it back, whatever the
 * footswitches do on the Play screen and whether the overdub still runs. */
static int test_looper_tap_stops_hold_undoes_in_every_mode(void)
{
    static const gp100_footswitch_mode_t modes[] = {
        GP100_FOOTSWITCH_MODE_PATCH, GP100_FOOTSWITCH_MODE_STOMP, GP100_FOOTSWITCH_MODE_MOMENTARY};

    for (size_t i = 0u; i < 6u; ++i) {
        const bool dubbing = i >= 3u;
        const gp100_looper_state_t runs = dubbing ? GP100_LOOPER_OVERDUBBING : GP100_LOOPER_PLAYING;

        CHECK(start_overdubbed_loop(modes[i % 3u], dubbing) == 0);
        SEND(button(PLUS, GP100_BUTTON_PRESS));                  /* nothing yet: it may become a hold */
        CHECK(looper.state == runs);
        SEND(button(PLUS, GP100_BUTTON_RELEASE));
        CHECK(looper.state == GP100_LOOPER_STOPPED && !looper.undo_done && play(0, 50));
        CHECK(press(MINUS) == 0 && play(0, 250) && looper.state == GP100_LOOPER_PLAYING && OVERDUB_HEARD);

        SEND(button(PLUS, GP100_BUTTON_PRESS));
        SEND(button(PLUS, GP100_BUTTON_HOLD));                   /* undo */
        CHECK(play(0, 250) && looper.state == GP100_LOOPER_PLAYING && looper.undo_done && FIRST_TAKE_HEARD);
        SEND(button(PLUS, GP100_BUTTON_RELEASE));                /* the end of a hold is no tap */
        CHECK(looper.state == GP100_LOOPER_PLAYING);
        CHECK(hold(PLUS) == 0 && play(0, 250) && looper.state == GP100_LOOPER_PLAYING && !looper.undo_done);
        CHECK(OVERDUB_HEARD);                                    /* redone */
        CHECK(hold(PLUS) == 0 && play(0, 100) && press(PLUS) == 0);
        CHECK(looper.state == GP100_LOOPER_STOPPED && looper.undo_done);  /* a tap keeps it undone */

        CHECK(on(GP100_EFFECT_PRE_FX) && on(GP100_EFFECT_DISTORTION) && ui.logical_preset == 0u);
        CHECK(mode_setting() == (int16_t)modes[i % 3u] && ui.mode == GP100_UI_MODE_LOOPER);
    }

    /* A hold while the overdub still runs ends it and takes it back; the loop plays on. */
    CHECK(start_overdubbed_loop(GP100_FOOTSWITCH_MODE_PATCH, true) == 0);
    CHECK(hold(PLUS) == 0 && play(0, 250) && looper.state == GP100_LOOPER_PLAYING && looper.undo_done && FIRST_TAKE_HEARD);

    /* A quick second tap comes as a double press: a tap as well. */
    CHECK(start_overdubbed_loop(GP100_FOOTSWITCH_MODE_PATCH, false) == 0);
    SEND(button(PLUS, GP100_BUTTON_DOUBLE_PRESS));
    SEND(button(PLUS, GP100_BUTTON_RELEASE));
    CHECK(looper.state == GP100_LOOPER_STOPPED && !looper.undo_done);
    return 0;
}

/* Holding + clears only a loop that had stopped before the foot came down. */
static int test_looper_hold_clears_only_a_stopped_loop(void)
{
    /* The first take: + stops at once, and holding it on keeps the take. */
    CHECK(open_looper(GP100_FOOTSWITCH_MODE_PATCH) == 0);
    CHECK(press(MINUS) == 0 && play(1000000, 100) && looper.state == GP100_LOOPER_RECORDING);
    SEND(button(PLUS, GP100_BUTTON_PRESS));
    CHECK(looper.state == GP100_LOOPER_STOPPED && play(0, 50));
    SEND(button(PLUS, GP100_BUTTON_HOLD));
    SEND(button(PLUS, GP100_BUTTON_RELEASE));
    CHECK(looper.state == GP100_LOOPER_STOPPED && looper.recorded_samples != 0u);
    CHECK(hold(PLUS) == 0 && looper.state == GP100_LOOPER_IDLE && looper.recorded_samples == 0u);

    /* A loop without an overdub, playing: the same. */
    CHECK(open_looper(GP100_FOOTSWITCH_MODE_STOMP) == 0);
    CHECK(press(MINUS) == 0 && play(1000000, 100) && press(MINUS) == 0 && play(0, 150));
    CHECK(looper.state == GP100_LOOPER_PLAYING && !gp100_looper_screen_hold_undoes(&looper));
    CHECK(hold(PLUS) == 0 && looper.state == GP100_LOOPER_STOPPED && looper.recorded_samples != 0u);
    CHECK(hold(PLUS) == 0 && looper.state == GP100_LOOPER_IDLE && looper.recorded_samples == 0u);

    /* With an overdub: stopped, a hold clears instead of undoing. */
    CHECK(start_overdubbed_loop(GP100_FOOTSWITCH_MODE_PATCH, false) == 0);
    CHECK(press(PLUS) == 0 && looper.state == GP100_LOOPER_STOPPED && play(0, 50));
    CHECK(hold(PLUS) == 0 && looper.state == GP100_LOOPER_IDLE && looper.recorded_samples == 0u);
    CHECK(!gp100_looper_screen_hold_undoes(&looper));
    return 0;
}

static int test_looper_both_footswitches_leave_the_loop_alone(void)
{
    /* + down first, then both: leaves the Looper; the loop runs on with its overdub. */
    CHECK(start_overdubbed_loop(GP100_FOOTSWITCH_MODE_MOMENTARY, false) == 0);
    SEND(button(PLUS, GP100_BUTTON_PRESS));
    CHECK(play(0, 20) && looper.state == GP100_LOOPER_PLAYING);
    SEND(UINT32_C(0x40010000));
    SEND(PAIR_TUNER);
    CHECK(ui.mode == GP100_UI_MODE_PLAY && play(0, 250) && looper.state == GP100_LOOPER_PLAYING);
    CHECK(!looper.undo_done && OVERDUB_HEARD);
    CHECK(on(GP100_EFFECT_PRE_FX) && on(GP100_EFFECT_DISTORTION));

    /* Leaving after a real undo does not bring the overdub back. */
    CHECK(start_overdubbed_loop(GP100_FOOTSWITCH_MODE_STOMP, false) == 0);
    CHECK(hold(PLUS) == 0 && play(0, 20));
    SEND(UINT32_C(0x40010000));
    SEND(PAIR_TUNER);
    CHECK(ui.mode == GP100_UI_MODE_PLAY && play(0, 20) && looper.undo_done);
    return 0;
}

/* Both footswitches, one a little before the other: what the first one did alone is taken back. */
static int leave(gp100_button_id_t first, int blocks_between)
{
    SEND(button(first, GP100_BUTTON_PRESS));
    CHECK(play(3000000, blocks_between));
    SEND(UINT32_C(0x40010000));
    CHECK(play(3000000, 20));
    SEND(PAIR_TUNER);
    CHECK(ui.mode == GP100_UI_MODE_PLAY && play(0, 250));
    return 0;
}

static int test_looper_leaving_takes_the_first_press_back(void)
{
    static const int gaps[] = {0, 1, 2, 3, 20, 200};           /* blocks of 1.5 ms: the same tick, in the fades, later */
    static int32_t mono_backup[GP100_LOOPER_MONO_BACKUP_SAMPLES];

    for (size_t n = 0u; n < 4u * sizeof(gaps) / sizeof(gaps[0]); ++n) {
        const int gap = gaps[n / 4u];
        const gp100_button_id_t first = n % 2u != 0u ? PLUS : MINUS;
        loop_position = n % 4u < 2u ? GP100_LOOPER_POST_EFFECTS : GP100_LOOPER_PRE_EFFECTS;
#define BACKUP() CHECK(gp100_looper_set_mono_overdub_backup(&looper, mono_backup, GP100_LOOPER_MONO_BACKUP_SAMPLES))

        CHECK(open_looper(GP100_FOOTSWITCH_MODE_PATCH) == 0);                          /* empty */
        BACKUP();
        CHECK(leave(first, gap) == 0 && looper.state == GP100_LOOPER_IDLE && looper.recorded_samples == 0u);

        for (int drums = 0; drums < 2; ++drums) {                                      /* playing, without an overdub */
            CHECK(open_looper(GP100_FOOTSWITCH_MODE_PATCH) == 0);
            BACKUP();
            CHECK(press(MINUS) == 0 && play(1000000, take_blocks) && press(MINUS) == 0 && play(0, 150));
            ui.drum_enabled = drums != 0;
            CHECK(leave(first, gap) == 0 && looper.state == GP100_LOOPER_PLAYING && FIRST_TAKE_HEARD);
            CHECK(!gp100_looper_screen_hold_undoes(&looper) && ui.drum_enabled == (drums != 0));
        }

        CHECK(press(PLUS) == 0 && looper.state == GP100_LOOPER_PLAYING);               /* (on Play now: not the Looper's) */
        CHECK(gp100_ui_runtime_set_mode(&ui, GP100_UI_MODE_LOOPER, &preset, &settings));
        CHECK(press(PLUS) == 0 && play(0, 50) && looper.state == GP100_LOOPER_STOPPED); /* stopped */
        CHECK(leave(first, gap) == 0 && looper.state == GP100_LOOPER_STOPPED && looper.recorded_samples != 0u);

        CHECK(start_overdubbed_loop(GP100_FOOTSWITCH_MODE_PATCH, true) == 0);          /* overdubbing: it stays in the loop */
        CHECK(leave(first, gap) == 0 && OVERDUB_HEARD);
        CHECK(looper.state == (first == MINUS ? GP100_LOOPER_PLAYING : GP100_LOOPER_OVERDUBBING));
    }
    loop_position = GP100_LOOPER_POST_EFFECTS;

    /* An earlier overdub stays too, also when leaving had begun a new one. */
    CHECK(start_overdubbed_loop(GP100_FOOTSWITCH_MODE_PATCH, false) == 0);
    CHECK(leave(MINUS, 0) == 0 && looper.state == GP100_LOOPER_PLAYING && OVERDUB_HEARD);
    CHECK(gp100_looper_screen_hold_undoes(&looper));            /* nothing was written: its undo is still there */
    CHECK(open_looper(GP100_FOOTSWITCH_MODE_PATCH) == 0);
    CHECK(press(MINUS) == 0 && play(1000000, take_blocks) && press(MINUS) == 0 && play(0, 150));
    CHECK(press(MINUS) == 0 && play(500000, 100) && press(MINUS) == 0 && play(0, 150));
    const int32_t level = loudest();
    CHECK(level > 1300000 && level < 2200000);
    CHECK(leave(MINUS, 20) == 0 && looper.state == GP100_LOOPER_PLAYING);          /* leaving plays 3000000 into it */
    const int32_t left = loudest();
    CHECK(left > 1300000 && left < 2200000);
    return 0;
}

/* The Mode knob erases no loop: it waits until the Looper is empty. */
static int test_looper_mode_knob_keeps_the_loop(void)
{
    const uint32_t pre = gp100_encoder_event_code(GP100_ENCODER_QUICK_2, true, 1u);
    const uint32_t post = gp100_encoder_event_code(GP100_ENCODER_QUICK_2, false, 1u);
    int16_t stored = -1;

    CHECK(open_looper(GP100_FOOTSWITCH_MODE_PATCH) == 0);
    SEND(pre);
    SEND(post);
    CHECK(looper.position == GP100_LOOPER_POST_EFFECTS && !looper.mode_refused);
    CHECK(press(MINUS) == 0 && play(1000000, take_blocks) && press(MINUS) == 0 && play(0, 150));
    SEND(post);                                                 /* it is POST already: nothing to say */
    CHECK(!looper.mode_refused);
    SEND(pre);
    CHECK(looper.mode_refused && (updates & GP100_UI_UPDATE_REDRAW) != 0u && (updates & GP100_UI_UPDATE_SETTINGS) == 0u);
    CHECK(looper.position == GP100_LOOPER_POST_EFFECTS && looper.state == GP100_LOOPER_PLAYING && FIRST_TAKE_HEARD);
    CHECK(gp100_settings_get_i16(&settings, GP100_SETTINGS_LOOPER_POSITION, &stored) && stored == GP100_LOOPER_POST_EFFECTS);
    CHECK(press(PLUS) == 0 && !looper.mode_refused && play(0, 50));
    SEND(pre);
    CHECK(looper.mode_refused && looper.recorded_samples != 0u);
    CHECK(hold(PLUS) == 0 && looper.recorded_samples == 0u);
    SEND(pre);
    CHECK(looper.position == GP100_LOOPER_PRE_EFFECTS && !looper.mode_refused);
    return 0;
}

/* What is written over the right footswitch: 1 = "Hold: undo", 2 = "Hold: redo", 0 = neither. */
static int right_footswitch_says_undo(void)
{
    static uint16_t pixels[GP100_UI_LOGICAL_WIDTH * GP100_UI_LOGICAL_HEIGHT];
    const gp100_looper_screen_snapshot_t snapshot = {.engine = &looper, .preset_name = "Momentary"};
    gp100_looper_screen_theme_t theme;
    gp100_display_canvas_t canvas;

    if (!gp100_looper_screen_default_theme(&theme, gp100_development_font_5x7(), NULL) ||
        !gp100_display_canvas_init(&canvas, pixels, GP100_UI_LOGICAL_WIDTH, GP100_UI_LOGICAL_HEIGHT, GP100_UI_LOGICAL_WIDTH) ||
        !gp100_looper_screen_render(&canvas, &snapshot, &theme)) {
        return -1;
    }
    if (ui_says(pixels, &gp100_smooth_small, 127, 73, 54, SMOOTH_CENTER, "Hold: undo", GP100_UI_FOREGROUND)) return 1;
    return ui_says(pixels, &gp100_smooth_small, 127, 73, 54, SMOOTH_CENTER, "Hold: redo", GP100_UI_FOREGROUND) ? 2 : 0;
}

static int test_looper_undo_before_the_effects(void)
{
    loop_position = GP100_LOOPER_PRE_EFFECTS;
    CHECK(start_overdubbed_loop(GP100_FOOTSWITCH_MODE_PATCH, false) == 0);
    CHECK(hold(PLUS) == 0);
    CHECK(play(0, 250) && looper.state == GP100_LOOPER_PLAYING && looper.undo_done);
    CHECK(FIRST_TAKE_HEARD);
    loop_position = GP100_LOOPER_POST_EFFECTS;
    return 0;
}

static int test_looper_too_long_for_undo_stops_at_once(void)
{
    const size_t half = sizeof(loop_storage) / sizeof(loop_storage[0]) / 2u;

    take_blocks = (int)(half / (GP100_LOOPER_FACTORY_BLOCK_FRAMES * 2u)) + 20;
    CHECK(open_looper(GP100_FOOTSWITCH_MODE_PATCH) == 0);
    CHECK(press(MINUS) == 0 && play(1000000, take_blocks) && press(MINUS) == 0 && play(0, 150));
    CHECK(looper.recorded_samples > half && press(MINUS) == 0 && play(3000000, 100) && looper.state == GP100_LOOPER_OVERDUBBING);
    CHECK(!gp100_looper_screen_hold_undoes(&looper) && right_footswitch_says_undo() == 0);
    SEND(button(PLUS, GP100_BUTTON_PRESS));
    CHECK(looper.state == GP100_LOOPER_STOPPED);
    SEND(button(PLUS, GP100_BUTTON_HOLD));                       /* nothing to undo, and no clear either */
    SEND(button(PLUS, GP100_BUTTON_RELEASE));
    CHECK(looper.state == GP100_LOOPER_STOPPED && looper.recorded_samples > half && !looper.undo_done);
    take_blocks = 100;
    return 0;
}

static int test_looper_undo_after_recording_goes_on_with_an_overdub(void)
{
    CHECK(open_looper(GP100_FOOTSWITCH_MODE_STOMP) == 0);
    CHECK(gp100_settings_set_i16(&settings, GP100_SETTINGS_LOOPER_DUB_AFTER_REC, 1));
    CHECK(press(MINUS) == 0 && play(1000000, 100) && press(MINUS) == 0);
    CHECK(play(1000000, 10));                                    /* the take's last block is still being played */
    CHECK(play(3000000, 120) && looper.state == GP100_LOOPER_OVERDUBBING);
    CHECK(gp100_looper_screen_hold_undoes(&looper) && right_footswitch_says_undo() == 1);
    CHECK(hold(PLUS) == 0 && play(0, 250) && looper.state == GP100_LOOPER_PLAYING && looper.undo_done);
    CHECK(FIRST_TAKE_HEARD && right_footswitch_says_undo() == 2);
    return 0;
}

static int test_looper_undo_leaves_the_drums_and_the_menu(void)
{
    /* Sync 1/4 and drums in the loop: they play on. */
    CHECK(open_looper(GP100_FOOTSWITCH_MODE_PATCH) == 0);
    CHECK(gp100_settings_set_i16(&settings, GP100_SETTINGS_LOOPER_DRUMS_OUT, 0));
    CHECK(gp100_settings_set_i16(&settings, GP100_SETTINGS_LOOPER_SYNC, 1));
    CHECK(gp100_looper_set_tempo(&looper, 44100u, 300u));
    gp100_looper_screen_apply_settings(&looper, &settings);
    CHECK(looper.sync_grid == 1u);
    uint8_t seen = 0u;
    bool drums = false;
    (void)gp100_looper_screen_follow_drums(&looper, &settings, &seen, &drums);
    CHECK(press(MINUS) == 0);
    looper.count_in_wait = false;                                /* the audio ends this wait when the drums are at their top */
    CHECK(gp100_looper_screen_follow_drums(&looper, &settings, &seen, &drums) && drums);
    CHECK(play(1000000, 100) && press(MINUS) == 0 && play(0, 300) && looper.state == GP100_LOOPER_PLAYING);
    CHECK(press(MINUS) == 0 && play(3000000, 100) && looper.state == GP100_LOOPER_OVERDUBBING);
    (void)gp100_looper_screen_follow_drums(&looper, &settings, &seen, &drums);
    CHECK(hold(PLUS) == 0 && play(0, 20));
    (void)gp100_looper_screen_follow_drums(&looper, &settings, &seen, &drums);
    CHECK(drums && looper.state == GP100_LOOPER_PLAYING);

    /* With the LOOP + DRUMS menu open the footswitch still undoes, and the menu stays. */
    CHECK(start_overdubbed_loop(GP100_FOOTSWITCH_MODE_PATCH, false) == 0);
    SEND(button(GP100_BUTTON_EDIT, GP100_BUTTON_PRESS));
    SEND(button(GP100_BUTTON_EDIT, GP100_BUTTON_RELEASE));
    CHECK(ui.loop_drums_menu.open);
    CHECK(hold(PLUS) == 0 && play(0, 20) && looper.undo_done && looper.state == GP100_LOOPER_PLAYING && ui.loop_drums_menu.open);
    return 0;
}

static int test_looper_undo_from_the_app_and_the_footswitch(void)
{
    bool cleared = false;

    CHECK(start_overdubbed_loop(GP100_FOOTSWITCH_MODE_PATCH, false) == 0);
    CHECK(right_footswitch_says_undo() == 1);
    CHECK(hold(PLUS) == 0 && play(0, 100) && looper.undo_done && right_footswitch_says_undo() == 2);
    CHECK(gp100_looper_screen_press(&looper, &settings, GP100_LOOPER_BUTTON_UNDO, &cleared));      /* the app: Redo */
    CHECK(play(0, 100) && !looper.undo_done && OVERDUB_HEARD && right_footswitch_says_undo() == 1);
    CHECK(gp100_looper_screen_press(&looper, &settings, GP100_LOOPER_BUTTON_UNDO, &cleared));      /* the app: Undo */
    CHECK(play(0, 100) && looper.undo_done && right_footswitch_says_undo() == 2);
    CHECK(hold(PLUS) == 0 && play(0, 100) && !looper.undo_done);                                   /* the foot: Redo */
    return 0;
}

int main(void)
{
    return test_tap_stays() || test_hold_switches_back() || test_both_footswitches_take_it_back() ||
           test_hold_never_leaves_momentary() || test_edit_pressed_while_held() ||
           test_preset_changed_while_held() || test_other_screens_and_tap_tempo() ||
           test_the_other_two_modes_are_as_before() || test_global_menu_and_record() || test_every_screen_draws() ||
           test_looper_tap_stops_hold_undoes_in_every_mode() || test_looper_hold_clears_only_a_stopped_loop() ||
           test_looper_both_footswitches_leave_the_loop_alone() || test_looper_leaving_takes_the_first_press_back() ||
           test_looper_mode_knob_keeps_the_loop() ||
           test_looper_undo_before_the_effects() || test_looper_too_long_for_undo_stops_at_once() ||
           test_looper_undo_after_recording_goes_on_with_an_overdub() || test_looper_undo_leaves_the_drums_and_the_menu() ||
           test_looper_undo_from_the_app_and_the_footswitch();
}
