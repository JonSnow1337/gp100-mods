/* Every screen with easy and with the longest content, in every theme of the app: it draws, no text is cut or leaves the
 * screen, and no text is written in (nearly) the color of what is under it. Only preset names may be cut.
 * gp100_smooth_text is wrapped by the linker (--wrap), so that every text of every screen passes the checks below.
 * "dump" as the first argument writes the pictures of the first theme to stdout: a name line, then 160 x 128 RGB565. */
#include "app/firmware_runtime.h"
#include "assets/ui/development_font.h"
#include "audio/effects/effect_catalog.h"
#include "ui/render/smooth_text.h"
#include "ui/render/ui_kit.h"
#include "ui/screens/drum_screen.h"
#include "ui/screens/edit_screen.h"
#include "ui/screens/expression_settings.h"
#include "ui/screens/factory_reset_screen.h"
#include "ui/screens/global_screen.h"
#include "ui/screens/guide_screen.h"
#include "ui/screens/hardware_test_screen.h"
#include "ui/screens/looper_screen.h"
#include "ui/screens/play_screen.h"
#include "ui/screens/preset_reorder_screen.h"
#include "ui/screens/save_screen.h"
#include "ui/screens/test_drive.h"
#include "ui/screens/tuner_screen.h"
#include "ui/ui_palette.h"
#include "themes.h"

#include <stdio.h>
#include <string.h>

#define PIXELS (GP100_UI_LOGICAL_WIDTH * GP100_UI_LOGICAL_HEIGHT)
#define WIDE_NAME "WWWWWWWWWWWW"        /* the widest a preset can be called: the only text that may be cut */

static uint16_t pixels[PIXELS];
static gp100_display_canvas_t canvas;
static const char *screen = "", *theme_name = "";
static int failures, screens;
static bool dump;

static void complain(const char *what, const char *text)
{
    fprintf(stderr, "%s, %s: %s '%s'\n", theme_name, screen, what, text);
    ++failures;
}

static int brightness(uint16_t color)       /* 0..255 */
{
    return ((color >> 11) * 8 * 30 + (color >> 5 & 63) * 4 * 59 + (color & 31) * 8 * 11) / 100;
}

/* The largest difference between the text color and a pixel in the middle line of the text's place. */
static int contrast(int left, int y, int width, uint16_t color)
{
    int most = 0;
    for (int x = left; x < left + width; ++x) {
        if (x < 0 || x >= (int)GP100_UI_LOGICAL_WIDTH || y < 0 || y >= (int)GP100_UI_LOGICAL_HEIGHT) continue;
        const int d = brightness(pixels[y * (int)GP100_UI_LOGICAL_WIDTH + x]) - brightness(color);
        if (d > most || -d > most) most = d < 0 ? -d : d;
    }
    return most;
}

int __real_gp100_smooth_text(gp100_display_canvas_t *c, const gp100_smooth_font_t *f, int x, int y, const char *text,
                             int max_width, gp100_smooth_align_t align, uint16_t color);
int __wrap_gp100_smooth_text(gp100_display_canvas_t *c, const gp100_smooth_font_t *f, int x, int y, const char *text,
                             int max_width, gp100_smooth_align_t align, uint16_t color)
{
    const int width = gp100_smooth_width(f, text) - 1;
    const int shown = width > max_width ? max_width : width;
    const int left = x - (align == SMOOTH_RIGHT ? shown + 1 : align == SMOOTH_CENTER ? (shown + 1) / 2 : 0);
    if (text[0] != '\0') {
        const bool name_may_be_cut = strstr(text, "WWWWWWWW") != NULL;
        if (width > max_width && !name_may_be_cut) complain("cut text", text);
        if (left < 0 || left + shown > (int)GP100_UI_LOGICAL_WIDTH) complain("text over the edge", text);
        if (c->pixels == pixels && contrast(left, y + f->cap_height / 2, shown, color) < 40) complain("unreadable text", text);
    }
    return __real_gp100_smooth_text(c, f, x, y, text, max_width, align, color);
}

static void begin(const char *name)
{
    screen = name;
    memset(pixels, 0, sizeof(pixels));
}

static void end(bool drawn)
{
    if (!drawn) complain("not drawn", "");
    ++screens;
    if (dump) {
        printf("%s\n", screen);
        fwrite(pixels, sizeof(pixels[0]), PIXELS, stdout);
    }
}

#define SHOW(name, call) do { begin(name); end(call); } while (0)

static gp100_play_effect_t any(int k)           /* some effect, a different one for each k */
{
    const int family = k % GP100_EFFECT_FAMILY_COUNT;
    int algorithm = k * 7 % 12;
    while (algorithm > 0 && gp100_effect_algorithm_name((gp100_effect_family_t)family, (size_t)algorithm) == NULL) --algorithm;
    return (gp100_play_effect_t){.family = (gp100_effect_family_t)family, .algorithm = (uint16_t)algorithm, .enabled = k % 4 != 1};
}

static gp100_edit_chain_card_t card(gp100_play_effect_t e)
{
    return (gp100_edit_chain_card_t){.family = e.family, .algorithm = e.algorithm, .present = true, .enabled = e.enabled};
}

static void slot(gp100_edit_screen_snapshot_t *s, int i, int kind, const char *label, const char *value, float ratio)
{
    gp100_edit_parameter_slot_t *q = &s->slots[i];
    q->kind = kind;
    strcpy(q->label, label);
    strcpy(q->value, value);
    q->raw_value = ratio;
    q->minimum = 0.0f;
    q->maximum = 1.0f;
    q->present = true;
}

static void preset_name(uint16_t preset, char name[GP100_PRESET_NAME_SIZE + 1u])
{
    static const char *const names[] = {"Foxy Blues", WIDE_NAME, "SUMMER DREAM", "Metal Rhythm", "Clean"};
    strcpy(name, names[preset % 5u]);
}

static void play_screens(void)
{
    const gp100_bitmap_font_t *f = gp100_development_font_5x7();
    gp100_play_screen_theme_t theme;
    gp100_play_screen_snapshot_t p = {.native = true, .logical_preset = 18u, .footswitch_mode = GP100_FOOTSWITCH_MODE_PATCH,
                                      .master_volume = 65u, .tempo_bpm = 120u, .preset_volume = 50u, .chain_count = 5u};
    (void)gp100_play_screen_default_theme(&theme, f, f, f);
    strcpy(p.preset_name, "Foxy Blues");
    for (int i = 0; i < 5; ++i) p.chain[i] = any(i + 2);

    gp100_play_screen_snapshot_t w = p;         /* everything at once, all at its longest */
    w.logical_preset = 197u;
    strcpy(w.preset_name, WIDE_NAME);
    w.master_volume = w.preset_volume = 100u;
    w.tempo_bpm = 250u;
    w.chain_count = GP100_PATCH_MAX_BLOCKS;
    for (int i = 0; i < (int)GP100_PATCH_MAX_BLOCKS; ++i) w.chain[i] = any(i);
    w.preset_modified = w.locked = w.drum_enabled = w.phones = w.tempo_global = w.expression_active = true;
    w.usb_shed = 9u;
    w.expression_pedal = any(5);
#define PLAY(name, s) SHOW(name, gp100_play_screen_render(&canvas, &(s), &theme))
    PLAY("Play, Patch", p);
    PLAY("Play, Patch full", w);

    static const int counts[] = {1, 2, 3, 8, 9, (int)GP100_PATCH_MAX_BLOCKS};
    for (int mode = GP100_FOOTSWITCH_MODE_STOMP; mode <= GP100_FOOTSWITCH_MODE_MOMENTARY; ++mode) {
        for (size_t n = 0u; n < sizeof(counts) / sizeof(counts[0]); ++n) {
            gp100_play_screen_snapshot_t q = p;
            q.footswitch_mode = (gp100_footswitch_mode_t)mode;
            q.stomp_count[0] = q.stomp_count[1] = (uint8_t)counts[n];
            for (int i = 0; i < counts[n]; ++i) {
                q.stomp_effects[0][i] = any(i);
                q.stomp_effects[1][i] = any(i + 4);
                q.stomp_effects[0][i].knob = i % 2 != 0;
                q.stomp_effects[0][i].knob_second = i % 4 == 1;
            }
            PLAY("Play, Stomp", q);
            q.io_warning = "Input gain changed";
            PLAY("Play, Stomp with a warning", q);
            q.unavailable_effects = true;
            PLAY("Play, Stomp with unavailable effects", q);
        }
    }
    for (uint16_t count = 2u; count <= GP100_SONG_SCENES; ++count) {
        gp100_play_screen_snapshot_t q = p;
        q.footswitch_mode = GP100_FOOTSWITCH_MODE_SCENE;
        q.scene_count = count;
        q.scene = (uint16_t)(count - 1u);
        for (uint16_t i = 0u; i < count; ++i) strcpy(q.scene_names[i], i == 0u ? "Clean" : "Clean 2");
        PLAY("Play, Scene", q);
        q.io_warning = "Input gain changed";
        PLAY("Play, Scene with a warning", q);
    }
    gp100_play_screen_snapshot_t both = w;      /* changed outputs and effects off for USB audio: two tags */
    both.footswitch_mode = GP100_FOOTSWITCH_MODE_STOMP;
    both.io_warning = "Input gain changed";
    PLAY("Play, Stomp full with both tags", both);

    gp100_play_screen_snapshot_t q = p;         /* a preset of the original firmware */
    q.native = false;
    q.chain_count = 0u;
    q.footswitch_mode = GP100_FOOTSWITCH_MODE_STOMP;
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < (int)GP100_PLAY_STOMP_ASSIGNMENTS_PER_SWITCH; ++j) q.stomp_family[i][j] = (uint16_t)(i * 3 + j);
    q.effect_enabled[1] = true;
    PLAY("Original preset", q);

    q = p; q.lock_progress = true; q.lock_progress_percent = 45u; PLAY("Locking", q);
    q.locked = true; q.lock_progress_percent = 100u; PLAY("Unlocking", q);
    q = p; q.save_notice = true; q.save_destination = 18u; PLAY("Saved", q);
    q = w; q.save_notice = true; q.save_destination = 196u; PLAY("Saved to another", q);
    q.save_failed = true; PLAY("Save failed", q);
    q = p; q.lock_notice = q.locked = true; PLAY("Locked note", q);
    q = w; q.unsaved_warning = true; PLAY("Unsaved note", q);
    q = p; q.tap_mode = true; PLAY("Tap tempo", q);
    q = w; q.usb_notice = true; PLAY("USB note", q);
    q = p; q.output_notice = true; PLAY("Jacks note", q);
    q = w; q.output_notice = true; PLAY("Phones note", q);
}

static void edit_screens(void)
{
    const gp100_bitmap_font_t *f = gp100_development_font_5x7();
    gp100_edit_screen_theme_t theme;
    (void)gp100_edit_screen_default_theme(&theme, f, f, f);
    gp100_edit_screen_snapshot_t e = {.logical_preset = 18u, .native_chain = true, .chain_capacity = GP100_PATCH_MAX_BLOCKS,
                                      .occupied_count = 5u, .page_count = 1u, .selected_position = 2u, .mode_label = "EDIT",
                                      .accent_rgb565 = GP100_UI_MODE_EDIT_COLOR, .hint = "[EDIT] effect  [EXIT] play"};
    strcpy(e.preset_name, "Foxy Blues");
    for (int i = 0; i < 5; ++i) e.cards[i] = card(any(i + 2));
    e.cards[2].enabled = true;
    e.selection_label = "Roland JC-120 2x12";
    slot(&e, 0, GP100_EDIT_SLOT_PARAMETER, "Gain", "45", 0.45f);
    slot(&e, 1, GP100_EDIT_SLOT_PARAMETER, "Tone", "60%", 0.6f);
    slot(&e, 2, GP100_EDIT_SLOT_PARAMETER, "Level", "-3dB", 0.5f);

    gp100_edit_screen_snapshot_t x = e;         /* full */
    x.logical_preset = 197u;
    strcpy(x.preset_name, "SUMMER DREAM");
    x.preset_modified = true;
    x.occupied_count = GP100_PATCH_MAX_BLOCKS;
    for (int i = 0; i < (int)GP100_PATCH_MAX_BLOCKS; ++i) x.cards[i] = card(any(i));
    x.selected_position = GP100_PATCH_MAX_BLOCKS / 2u;
    x.selection_label = "Fender '59 Bassman 4x10";
    x.page_count = 6u;
    x.page_index = 2u;
    slot(&x, 0, GP100_EDIT_SLOT_PARAMETER, "Low cut", "20kHz", 0.9f);
    slot(&x, 1, GP100_EDIT_SLOT_PARAMETER, "Pre Delay", "999ms", 0.5f);
    slot(&x, 2, GP100_EDIT_SLOT_PARAMETER, "Feedback", "-12.5dB", 0.2f);
    x.hint = "[PARA] page  [EDIT] effect";
#define EDIT(name, s) SHOW(name, gp100_edit_screen_render(&canvas, &(s), &theme))
    EDIT("Edit", e);
    EDIT("Edit full", x);

    gp100_edit_screen_snapshot_t h = e, y = x;
    h.manage_signal_chain = y.manage_signal_chain = true;
    h.mode_label = y.mode_label = "CHAIN";
    h.accent_rgb565 = y.accent_rgb565 = GP100_UI_MODE_CHAIN_COLOR;
    h.hint = "[PARA] select  [EDIT] menu";
    y.hint = "[HOLD PARA] edit  [EXIT] back";
    y.page_count = 1u;
    y.page_index = 0u;
    memset(h.slots, 0, sizeof(h.slots));
    memset(y.slots, 0, sizeof(y.slots));
    h.cards[2].footswitches = 1u;
    slot(&h, 0, GP100_EDIT_SLOT_STOMP_SWITCH, "Footsw.", "-", 0.0f);
    slot(&h, 2, GP100_EDIT_SLOT_ALGORITHM, "Order", "Move", 0.0f);
    y.cards[y.selected_position].footswitches = 3u;
    y.cards[y.selected_position].expression_assigned = true;
    slot(&y, 0, GP100_EDIT_SLOT_STOMP_SWITCH, "Footsw.", "Both", 0.0f);
    slot(&y, 1, GP100_EDIT_SLOT_ALGORITHM, "Undo", "Turn", 0.0f);
    slot(&y, 2, GP100_EDIT_SLOT_ALGORITHM, "Order", "Move", 0.0f);
    EDIT("Signal chain", h);
    EDIT("Signal chain full", y);

    gp100_edit_screen_snapshot_t n = h;
    n.selected_position = 5u;
    memset(n.slots, 0, sizeof(n.slots));
    n.panel_title = "Empty slot";
    n.panel_value = "Press PARA to add";
    n.hint = "[PARA] add  [EXIT] back";
    EDIT("Add place", n);

    n = x;
    n.occupied_count = 0u;
    memset(n.cards, 0, sizeof(n.cards));
    n.selected_position = 0u;
    memset(n.slots, 0, sizeof(n.slots));
    n.page_count = 1u;
    n.page_index = 0u;
    n.panel_title = "No effects in this preset";
    n.panel_value = "Hold PARA to add effects";
    n.hint = "[HOLD PARA] signal chain";
    EDIT("No effects", n);

    n = e;
    n.mode_label = "SWAP";
    n.accent_rgb565 = GP100_UI_MODE_PICKER_COLOR;
    memset(n.slots, 0, sizeof(n.slots));
    slot(&n, 0, GP100_EDIT_SLOT_ALGORITHM, "Group", "Drive", 0.0f);
    slot(&n, 1, GP100_EDIT_SLOT_ALGORITHM, "Effect", "3/18", 0.0f);
    slot(&n, 2, GP100_EDIT_SLOT_ALGORITHM, "Preview", "ON", 1.0f);
    n.hint = "[PARA] keep  [EXIT] cancel";
    EDIT("Pick effect", n);
    n.panel_title = "Discard this effect?";
    n.panel_value = "Fender '59 Bassman 4x10";
    n.hint = "[PARA] keep  [EXIT] discard";
    EDIT("Discard", n);

    static const char *const actions[] = {"Insert before", "Remove", "Assign EXP", "Knob on -/+", "Clear preset"};
    n = h;
    n.mode_label = "MENU";
    n.menu_items = actions;
    n.menu_count = 5u;
    n.menu_selected = 4u;
    n.hint = "[PARA] select  [EXIT] back";
    EDIT("Effect menu", n);

    n = h;
    n.mode_label = "EXP";
    memset(n.slots, 0, sizeof(n.slots));
    slot(&n, 0, GP100_EDIT_SLOT_ALGORITHM, "Knob", "Gain", 0.0f);
    slot(&n, 1, GP100_EDIT_SLOT_ALGORITHM, "Heel", "0", 0.0f);
    slot(&n, 2, GP100_EDIT_SLOT_ALGORITHM, "Toe", "100", 0.0f);
    n.hint = "[PARA] apply  [EXIT] cancel";
    EDIT("Assign EXP", n);

    n = y;
    n.mode_label = "KNOB";
    memset(n.slots, 0, sizeof(n.slots));
    slot(&n, 0, GP100_EDIT_SLOT_ALGORITHM, "On -/+", "Feedback", 0.0f);
    slot(&n, 1, GP100_EDIT_SLOT_ALGORITHM, "Footsw.", "Both", 0.0f);
    slot(&n, 2, GP100_EDIT_SLOT_ALGORITHM, "Pressed", "20kHz", 0.0f);
    n.hint = "-/+ move 4 knobs already";
    n.hint_is_warning = true;
    EDIT("Knob on footswitch", n);

    n = h;
    memset(n.slots, 0, sizeof(n.slots));
    n.panel_title = "Clear preset?";
    n.panel_value = "Removes all 5 effects";
    n.hint = "[PARA] clear  [EXIT] cancel";
    EDIT("Clear preset", n);

    n = x;
    n.cards[n.selected_position].algorithm = GP100_PATCH_UNKNOWN_ALGORITHM;
    n.selection_label = "Unknown FX";
    memset(n.slots, 0, sizeof(n.slots));
    n.page_count = 1u;
    n.page_index = 0u;
    n.panel_title = "Unavailable";
    n.panel_value = "Press EDIT to replace";
    n.hint = "Memory budget reached";
    n.hint_is_warning = true;
    EDIT("Unavailable", n);
}

static void save_screens(void)
{
    const gp100_bitmap_font_t *f = gp100_development_font_5x7();
    gp100_save_screen_theme_t theme;
    gp100_save_screen_state_t s = {.cursor = 5u, .destination = 18u, .source = 18u};
    (void)gp100_save_screen_default_theme(&theme, f, f, f);
    strcpy(s.name, "Foxy Blues");
    SHOW("Save", gp100_save_screen_render(&canvas, &s, "Foxy Blues", &theme));
    strcpy(s.name, "WWWWWWWWWWW");
    s.cursor = 10u;
    s.destination = 196u;
    SHOW("Save, long", gp100_save_screen_render(&canvas, &s, "MMMMMMMMMMMM", &theme));
    s.confirming = true;
    SHOW("Overwrite, long", gp100_save_screen_render(&canvas, &s, "MMMMMMMMMMMM", &theme));
    strcpy(s.name, "Foxy Blues");
    s.destination = 19u;
    SHOW("Overwrite", gp100_save_screen_render(&canvas, &s, "Old Blues", &theme));

    gp100_preset_reorder_t order = {.cursor = 5u};
    SHOW("Reorder", gp100_preset_reorder_render(&canvas, &order, preset_name));
    order.cursor = 196u;
    order.from = 190u;
    order.moving = true;
    SHOW("Reorder, moving", gp100_preset_reorder_render(&canvas, &order, preset_name));
}

static void looper_screens(void)
{
    const gp100_bitmap_font_t *f = gp100_development_font_5x7();
    gp100_looper_screen_theme_t theme;
    gp100_looper_engine_t g = {.sample_rate_hz = 44100u, .record_level = 50u, .playback_level = 50u, .state = GP100_LOOPER_PLAYING,
                               .storage_capacity_samples = 44100u * 2u * 90u, .recorded_samples = 44100u * 2u * 12u,
                               .position = GP100_LOOPER_POST_EFFECTS};
    gp100_looper_screen_snapshot_t l = {.engine = &g, .preset_name = "Foxy Blues", .logical_preset_index = 18u,
                                        .tempo_bpm = 120u, .tempo_from_patch = true, .drum_bar = GP100_LOOPER_DRUM_BAR_HIDE};
    (void)gp100_looper_screen_default_theme(&theme, f, f);
#define LOOP(name) SHOW(name, gp100_looper_screen_render(&canvas, &l, &theme))
    LOOP("Looper playing");
    g.undo_ready = true;
    LOOP("Looper, undo");
    g.undo_done = true;
    LOOP("Looper, redo");
    g.undo_ready = g.undo_done = false;
    g.state = GP100_LOOPER_STOPPED;
    g.sync_grid = 3u;
    g.record_level = g.playback_level = GP100_LOOPER_MAX_LEVEL;
    l.preset_name = WIDE_NAME;
    l.logical_preset_index = 197u;
    l.tempo_bpm = 250u;
    l.tempo_global = true;
    l.drum_bar = 0u;
    g.recorded_samples = g.storage_capacity_samples;
    LOOP("Looper stopped, long");
    g.mode_refused = true;
    LOOP("Looper, Mode knob refused");
    g.mode_refused = false;
    g.state = GP100_LOOPER_IDLE;
    g.recorded_samples = 0u;
    LOOP("Looper empty");
    g.count_in_wait = true;
    g.state = GP100_LOOPER_RECORDING;
    g.count_in_beat = 3u;
    g.count_in_beats = 9u;
    g.drum_waiting = true;
    LOOP("Looper count-in");
    g.count_in_wait = false;
    g.count_in_beat = 0u;
    g.drum_waiting = false;
    g.recorded_samples = 44100u * 2u * 12u;
    LOOP("Looper recording");
    g.state = GP100_LOOPER_OVERDUBBING;
    LOOP("Looper overdub");
    l.menu.open = true;
    l.menu.selected = 1u;
    l.menu.value[1] = 1u;
    l.menu.patch_bpm = l.menu.drum_bpm = 120u;
    l.menu.drums_on = true;
    LOOP("Looper menu");
    l.menu.selected = 2u;
    l.menu.value[2] = 1u;
    l.menu.value[3] = 3u;
    l.menu.tempo_global = true;
    l.menu.patch_bpm = 250u;
    LOOP("Looper menu, long");
}

static bool drum(gp100_drum_screen_snapshot_t *d, const gp100_drum_screen_theme_t *theme)
{
    for (unsigned style = 0u; style < 100u; ++style) {
        d->absolute_style = (uint8_t)style;
        for (unsigned in_genre = 0u; in_genre < 40u; ++in_genre) {
            d->style_in_genre = (uint8_t)in_genre;
            if (gp100_drum_screen_render(&canvas, d, theme)) return true;
        }
    }
    return false;
}

static void drum_screens(void)
{
    const gp100_bitmap_font_t *f = gp100_development_font_5x7();
    gp100_drum_screen_theme_t theme;
    gp100_drum_screen_snapshot_t d = {.enabled = true, .genre = 4u, .tempo_bpm = 120u, .volume = 60u};
    (void)gp100_drum_screen_default_theme(&theme, f, f);
    SHOW("Drum", drum(&d, &theme));
    d.genre = 1u;
    d.volume = 99u;
    d.tempo_bpm = d.shown_tempo = 250u;
    d.bpm_from_patch = true;
    d.enabled = false;
    d.count_in_beat = 4u;
    SHOW("Drum count-in", drum(&d, &theme));
    d.count_in_beat = 0u;
    d.menu.open = true;
    d.menu.drum_bpm = 120u;
    d.genre = 4u;
    SHOW("Drum menu", drum(&d, &theme));
    d.menu.selected = 3u;
    d.menu.value[3] = 3u;
    d.menu.value[0] = 1u;
    d.menu.patch_bpm = 250u;
    SHOW("Drum menu, long", drum(&d, &theme));
}

static void tuner_screens(void)
{
    const gp100_bitmap_font_t *f = gp100_development_font_5x7();
    gp100_tuner_screen_theme_t theme;
    gp100_tuner_model_t t = {.reference_hz = 440u, .tuning = 1u, .tuned_mask = 1u};
    (void)gp100_tuner_screen_default_theme(&theme, f, f);
    t.reading.valid = true;
    t.reading.target_note_index = t.reading.stable_note_index = 29u;
    t.reading.target_cents = 2;
    t.reading.target_string = 1u;
#define TUNE(name) SHOW(name, gp100_tuner_screen_render(&canvas, &t, &theme))
    TUNE("Tuner");
    gp100_tuner_model_t u = t;
    u.tuning = 9u;
    u.capo = 12u;
    u.string_manual = true;
    u.reading.target_note_index = 38u;
    u.reading.target_cents = -173;
    u.reading.stable_note_index = 28u;
    u.tuned_mask = 127u;
    t = u;
    TUNE("Tuner, 7 strings");
    t.tuning = 0u;
    t.string_manual = false;
    t.capo = 0u;
    t.reading.target_note_index = 53u;
    t.reading.target_cents = -7;
    TUNE("Tuner chromatic");
    t.reading.valid = false;
    t.output_mode = GP100_TUNER_OUTPUT_BYPASS;
    t.view = GP100_TUNER_VIEW_STROBE;
    TUNE("Tuner strobe");
    t = u;
    t.view = GP100_TUNER_VIEW_STRUM;
    t.tuning = 1u;
    t.capo = 0u;
    t.string_manual = false;
    t.strum_shown = true;
    t.strum.string_count = 6u;
    t.strum.sounding = 63u;
    for (int i = 0; i < 6; ++i) t.strum.cents[i] = (int8_t)((i - 2) * 4);
    TUNE("Strum");
    t.tuning = 9u;
    t.capo = 12u;
    t.strum.string_count = 7u;
    t.strum.sounding = 119u;
    for (int i = 0; i < 7; ++i) t.strum.cents[i] = i % 2 != 0 ? -50 : 50;
    TUNE("Strum, 7 strings");
    t.menu_open = true;
    t.tuning = 1u;
    t.capo = 0u;
    t.view = 0u;
    TUNE("Tuner menu");
    t.tuning = 9u;
    t.capo = 12u;
    t.view = GP100_TUNER_VIEW_STROBE;
    t.string_manual = true;
    t.menu_row = 3u;
    TUNE("Tuner menu, long");
}

static void global_screens(void)
{
    gp100_settings_record_t settings;
    gp100_global_screen_snapshot_t s;
    gp100_global_screen_theme_t theme;
    const gp100_bitmap_font_t *f = gp100_development_font_5x7();
    (void)gp100_make_development_settings(&settings);
    (void)gp100_global_screen_default_theme(&theme, f, f, f);
    static char name[32];
    for (int item = 0; item < (int)GP100_GLOBAL_MENU_ITEMS; ++item) {
        unsigned pages = 1u;
        for (unsigned page = 0u; page < pages; ++page) {
            if (!gp100_global_screen_snapshot_from_settings(&s, &settings, (gp100_global_menu_item_t)item, page, "9.9.9")) break;
            pages = s.page_count != 0u ? s.page_count : 1u;
            (void)snprintf(name, sizeof(name), "Global %d, page %u", item, page);
            SHOW(name, gp100_global_screen_render(&canvas, &s, &theme));
        }
    }
}

static void other_screens(void)
{
    const gp100_bitmap_font_t *f = gp100_development_font_5x7();
    gp100_expression_settings_theme_t theme;
    gp100_expression_settings_snapshot_t v = {0};
    (void)gp100_expression_settings_default_theme(&theme, f, f);
    strcpy(v.controls[0].label, "Min");
    strcpy(v.controls[0].value, "0");
    strcpy(v.controls[1].label, "Max");
    strcpy(v.controls[1].value, "100");
    v.controls[0].present = v.controls[1].present = true;
    for (int item = 0; item < (int)GP100_EXPRESSION_MENU_ITEMS; ++item) {
        v.selected_item = (gp100_expression_menu_item_t)item;
        SHOW("EXP menu", gp100_expression_settings_render(&canvas, &v, &theme));
    }
    gp100_expression_calibration_t calibration = {0};
    for (int step = GP100_EXPRESSION_CALIBRATE_HEEL; step <= GP100_EXPRESSION_CALIBRATE_SAVE_FAILED; ++step) {
        calibration.step = (gp100_expression_calibration_step_t)step;
        SHOW("Calibrate", gp100_expression_calibration_render(&canvas, &calibration, &theme));
    }

    gp100_factory_reset_theme_t reset_theme;
    gp100_factory_reset_state_t reset = {.phase = GP100_FACTORY_RESET_CONFIRM};
    (void)gp100_factory_reset_default_theme(&reset_theme, f, f);
    SHOW("Reset, cancel", gp100_factory_reset_render(&canvas, &reset, &reset_theme));
    reset.reset_selected = true;
    SHOW("Reset, confirm", gp100_factory_reset_render(&canvas, &reset, &reset_theme));
    reset.phase = GP100_FACTORY_RESET_PROGRESS;
    reset.completed_steps = reset.total_steps = 10u;
    SHOW("Resetting", gp100_factory_reset_render(&canvas, &reset, &reset_theme));
    reset.phase = GP100_FACTORY_RESET_COMPLETE;
    SHOW("Reset done", gp100_factory_reset_render(&canvas, &reset, &reset_theme));

    static char name[32];
    for (int page = 0; page < (int)GP100_GUIDE_PAGE_COUNT; ++page) {
        (void)snprintf(name, sizeof(name), "Guide %d", page + 1);
        SHOW(name, gp100_guide_screen_render(&canvas, (size_t)page) && gp100_guide_page_fits((size_t)page));
    }

    gp100_hardware_test_t test = {.encoder_value = 5};
    gp100_hardware_test_snapshot_t hs = {.hardware_info = "V1.0", .version = "9.9.9", .hardware_variant = "GP-100",
                                         .tuner_value = 12, .pedal_value = 255, .encoder_id = 1, .test = &test};
    const gp100_hardware_test_theme_t hardware = {.regular_font = f, .small_font = f};
    SHOW("Hardware test", gp100_hardware_test_render(&canvas, &hs, &hardware));
    test.completion_visible = test.effect_enabled = true;
    SHOW("Hardware test done", gp100_hardware_test_render(&canvas, &hs, &hardware));

    gp100_test_drive_open();
    SHOW("Test Drive", gp100_test_drive_render(&canvas));
    gp100_test_drive_close();
}

int main(int argc, char **argv)
{
    dump = argc > 1 && strcmp(argv[1], "dump") == 0;
    if (!gp100_display_canvas_init(&canvas, pixels, GP100_UI_LOGICAL_WIDTH, GP100_UI_LOGICAL_HEIGHT, GP100_UI_LOGICAL_WIDTH)) {
        return 1;
    }
    for (size_t t = 0u; t < sizeof(themes) / sizeof(themes[0]); ++t) {
        theme_name = themes[t].name;
        if (!gp100_ui_theme_load(themes[t].block, sizeof(themes[t].block))) {
            complain("the theme does not load", theme_name);
            continue;
        }
        play_screens();
        edit_screens();
        save_screens();
        looper_screens();
        drum_screens();
        tuner_screens();
        global_screens();
        other_screens();
        if (dump) break;
    }
    fprintf(stderr, "%d screens, %d complaints\n", screens, failures);
    return failures != 0;
}
