#include "drum_screen.h"

#include "ui/render/ui_kit.h"
#include "ui/ui_palette.h"

#include "play_screen.h"
#include "rhythm/rhythm_player.h"
#include "protocol/midi/sysex/vendor_sysex_performance.h"


#include <stddef.h>

static const char *const genre_names[GP100_DRUM_GENRE_COUNT] = {
    "Electronic", "Rock", "Funk", "Pop",
    "Blues", "World", "Jazz", "Metro"
};

/* The product manual's 100 rhythm entries, in the factory absolute order. */
static const char *const style_names[GP100_DRUM_FACTORY_STYLE_COUNT] = {
    "D&B", "Electr01", "Electr02", "Techno", "TripHop", "E-POP",
    "Break", "H-Hop1", "H-Hop2", "H-Hop3", "H-Hop4",
    "Prog", "Rock 1", "Rock 2", "Rock 3", "Surfin", "Shuffle",
    "R'n'R", "Ballad", "SF3/4", "Rock5/4", "Classic", "SF4/4",
    "Garag", "Hard 1", "Hard 2", "Nu 1", "Nu 2", "Metal 1",
    "Metal 2", "Punk 1", "Punk 2", "Punk 3", "Punk 4", "Punk 5",
    "P Punk 1", "P Punk 2", "EMO", "Core", "Nwave", "P Rock 1",
    "P Rock 2", "P Rock 3", "Hard 3",
    "Funk 1", "Funk 2", "Funk 3", "Funk 4",
    "Pub", "Pop 1", "Pop 2", "Pop 3",
    "Blues 1", "Blues 2", "Blues 3", "B-grass", "Country", "Folk",
    "Blues 4",
    "Latin 1", "Latin 2", "Latin 3", "Pop 1", "Pop 2", "Bossa1",
    "Bossa2", "Beguine", "Mazuke", "Samba", "Army", "March 1",
    "March 2", "Musette", "NuAge1", "NuAge2", "Polka", "Tango",
    "Ska", "Waltz", "RAG1", "RAG2", "World",
    "Jazz 1", "Jazz 2", "Jazz 3", "Jazz 4", "Funk 1", "Funk2",
    "Funk3", "Fusion",
    "1/4", "2/4", "3/4", "4/4", "5/4", "6/4", "7/4", "6/8",
    "7/8", "9/8"
};

static bool get_setting(const gp100_settings_record_t *settings,
                        gp100_settings_field_t field,
                        uint16_t *value)
{
    int16_t signed_value;

    if (!gp100_settings_get_i16(settings, field, &signed_value) ||
        signed_value < 0) {
        return false;
    }
    *value = (uint16_t)signed_value;
    return true;
}

static bool snapshot_is_valid(
    const gp100_drum_screen_snapshot_t *snapshot)
{
    uint16_t actual_genre;
    uint16_t actual_style_in_genre;

    return snapshot != NULL &&
           snapshot->genre < GP100_DRUM_GENRE_COUNT &&
           snapshot->absolute_style < GP100_DRUM_FACTORY_STYLE_COUNT &&
           snapshot->tempo_bpm >= GP100_RHYTHM_MIN_TEMPO_BPM &&
           snapshot->tempo_bpm <= GP100_RHYTHM_MAX_TEMPO_BPM &&
           snapshot->volume <= 99u &&
           gp100_rhythm_style_location(
               snapshot->absolute_style, &actual_genre,
               &actual_style_in_genre) &&
           snapshot->genre == actual_genre &&
           snapshot->style_in_genre == actual_style_in_genre;
}

bool gp100_drum_screen_snapshot_from_settings(
    gp100_drum_screen_snapshot_t *snapshot,
    const gp100_settings_record_t *settings,
    bool enabled)
{
    if (snapshot == NULL || settings == NULL ||
        !get_setting(settings, GP100_SETTINGS_DRUM_GENRE,
                     &snapshot->genre) ||
        !get_setting(settings, GP100_SETTINGS_DRUM_STYLE,
                     &snapshot->absolute_style) ||
        !get_setting(settings, GP100_SETTINGS_DRUM_STYLE_IN_GENRE,
                     &snapshot->style_in_genre) ||
        !get_setting(settings, GP100_SETTINGS_DRUM_TEMPO,
                     &snapshot->tempo_bpm) ||
        !get_setting(settings, GP100_SETTINGS_DRUM_VOLUME,
                     &snapshot->volume)) {
        return false;
    }
    uint16_t from_patch = 0u;
    (void)get_setting(settings, GP100_SETTINGS_DRUM_BPM_FROM_PATCH, &from_patch);
    uint16_t global_tempo = 0u;
    (void)get_setting(settings, GP100_SETTINGS_TEMPO_SOURCE, &global_tempo);
    /* Global tempo overrides "Drums own": the drums always follow it. */
    snapshot->bpm_from_patch = from_patch == 1u || global_tempo == 1u;
    snapshot->shown_tempo = 0u;
    snapshot->count_in_beat = 0u;
    snapshot->waiting = false;
    snapshot->menu = (gp100_loop_drums_menu_view_t){0};
    snapshot->enabled = enabled;
    return snapshot_is_valid(snapshot);
}

static bool read_nonnegative_setting(
    const gp100_settings_record_t *settings,
    gp100_settings_field_t field,
    uint16_t *value)
{
    return get_setting(settings, field, value);
}

static bool write_setting(gp100_settings_record_t *settings,
                          gp100_settings_field_t field,
                          uint16_t value)
{
    return gp100_settings_set_i16(settings, field, (int16_t)value);
}

static uint16_t clamp_step(uint16_t value,
                           uint16_t minimum,
                           uint16_t maximum,
                           bool increase)
{
    if (increase) {
        return value < minimum ? minimum
             : value < maximum ? (uint16_t)(value + 1u) : maximum;
    }
    return value > maximum ? maximum
         : value > minimum ? (uint16_t)(value - 1u) : minimum;
}

bool gp100_drum_adjust_setting(
    gp100_settings_record_t *settings,
    gp100_drum_control_t control,
    bool increase)
{
    uint16_t genre;
    uint16_t first_style;
    uint16_t next_first_style;
    uint16_t value;
    uint16_t maximum;
    bool updated;

    if (settings == NULL ||
        (unsigned)control > (unsigned)GP100_DRUM_CONTROL_GENRE) {
        return false;
    }
    switch (control) {
    case GP100_DRUM_CONTROL_STYLE:
        if (!read_nonnegative_setting(
                settings, GP100_SETTINGS_DRUM_GENRE, &genre) ||
            !read_nonnegative_setting(
                settings, GP100_SETTINGS_DRUM_STYLE_IN_GENRE, &value) ||
            !gp100_rhythm_genre_first_style(genre, &first_style)) {
            return false;
        }
        if (genre + 1u < GP100_DRUM_GENRE_COUNT) {
            if (!gp100_rhythm_genre_first_style(
                    (uint16_t)(genre + 1u), &next_first_style)) {
                return false;
            }
            maximum = (uint16_t)(next_first_style - first_style - 1u);
        } else {
            maximum = (uint16_t)(
                GP100_DRUM_FACTORY_STYLE_COUNT - first_style - 1u);
        }
        value = clamp_step(value, 0u, maximum, increase);
        updated = write_setting(
                      settings, GP100_SETTINGS_DRUM_STYLE_IN_GENRE,
                      value) &&
                  write_setting(
                      settings, GP100_SETTINGS_DRUM_STYLE,
                      (uint16_t)(first_style + value));
        break;
    case GP100_DRUM_CONTROL_TEMPO:
        if (!read_nonnegative_setting(
                settings, GP100_SETTINGS_DRUM_TEMPO, &value)) {
            return false;
        }
        value = clamp_step(value, GP100_RHYTHM_MIN_TEMPO_BPM,
                           GP100_RHYTHM_MAX_TEMPO_BPM, increase);
        updated = write_setting(
            settings, GP100_SETTINGS_DRUM_TEMPO, value);
        break;
    case GP100_DRUM_CONTROL_VOLUME:
        if (!read_nonnegative_setting(
                settings, GP100_SETTINGS_DRUM_VOLUME, &value)) {
            return false;
        }
        value = clamp_step(value, 0u, 99u, increase);
        updated = write_setting(
            settings, GP100_SETTINGS_DRUM_VOLUME, value);
        break;
    case GP100_DRUM_CONTROL_GENRE:
        if (!read_nonnegative_setting(
                settings, GP100_SETTINGS_DRUM_GENRE, &genre)) {
            return false;
        }
        genre = clamp_step(
            genre, 0u, GP100_DRUM_GENRE_COUNT - 1u, increase);
        if (!gp100_rhythm_genre_first_style(genre, &first_style)) {
            return false;
        }
        updated = write_setting(
                      settings, GP100_SETTINGS_DRUM_GENRE, genre) &&
                  write_setting(
                      settings, GP100_SETTINGS_DRUM_STYLE,
                      first_style) &&
                  write_setting(
                      settings, GP100_SETTINGS_DRUM_STYLE_IN_GENRE,
                      0u);
        break;
    default:
        return false;
    }
    if (updated) {
        gp100_settings_update_crc(settings);
    }
    return updated;
}

bool gp100_drum_toggle_playback(bool *enabled)
{
    if (enabled == NULL) {
        return false;
    }
    *enabled = !*enabled;
    return true;
}

static bool drum_global_tempo(const gp100_settings_record_t *settings)
{
    int16_t source = 0;
    return gp100_settings_get_i16(settings, GP100_SETTINGS_TEMPO_SOURCE, &source) && source == 1;
}

gp100_drum_event_result_t gp100_drum_handle_event(
    gp100_settings_record_t *settings,
    gp100_preset_record_t *preset,
    uint16_t *logical_preset,
    bool *enabled,
    bool *drum_release_guard,
    gp100_loop_drums_menu_t *menu,
    const gp100_event_t *event,
    gp100_ui_mode_t *next_mode)
{
    gp100_ui_control_event_t decoded;
    gp100_ui_mode_t target;
    int16_t from_patch = 0;

    if (settings == NULL || preset == NULL || logical_preset == NULL ||
        enabled == NULL || drum_release_guard == NULL || menu == NULL ||
        event == NULL || next_mode == NULL ||
        !gp100_decode_ui_control_event(event, &decoded)) {
        return GP100_DRUM_EVENT_INVALID;
    }
    if (menu->open) {
        /* LOOP + DRUMS menu; the footswitches and the other buttons keep working. */
        switch (gp100_loop_drums_menu_handle(menu, settings, &decoded)) {
        case GP100_LOOP_DRUMS_MENU_INVALID: return GP100_DRUM_EVENT_INVALID;
        case GP100_LOOP_DRUMS_MENU_SWALLOWED: return GP100_DRUM_EVENT_UNHANDLED;
        case GP100_LOOP_DRUMS_MENU_VIEW: return GP100_DRUM_EVENT_MENU_CHANGED;
        case GP100_LOOP_DRUMS_MENU_SETTINGS: return GP100_DRUM_EVENT_SETTINGS_CHANGED;
        case GP100_LOOP_DRUMS_MENU_EDIT_TONE:
            *next_mode = GP100_UI_MODE_EDIT;
            return GP100_DRUM_EVENT_MODE_CHANGED;
        default: break;
        }
    } else if (decoded.kind == GP100_UI_CONTROL_BUTTON && decoded.action == GP100_BUTTON_RELEASE &&
               decoded.control == GP100_BUTTON_EDIT) {
        menu->open = true;
        return GP100_DRUM_EVENT_MENU_CHANGED;
    }
    /* BPM from patch: the BPM knob changes the patch's tempo (drums and delays together). */
    if (decoded.kind == GP100_UI_CONTROL_ENCODER &&
        decoded.control == (uint8_t)GP100_DRUM_CONTROL_TEMPO &&
        gp100_settings_get_i16(settings, GP100_SETTINGS_DRUM_BPM_FROM_PATCH, &from_patch) &&
        (from_patch == 1 || drum_global_tempo(settings))) {
        const uint16_t previous = gp100_preset_tempo_bpm(preset);
        uint16_t adjusted = previous;
        unsigned steps = decoded.amount > 1u ? decoded.amount : 1u;
        do {
            adjusted = clamp_step(adjusted, 40u, 250u, decoded.action == GP100_BUTTON_PRESS);
        } while (--steps != 0u);
        if (adjusted == previous) {
            return GP100_DRUM_EVENT_UNHANDLED;
        }
        if (!gp100_preset_set_tempo_bpm(preset, adjusted)) {
            return GP100_DRUM_EVENT_INVALID;
        }
        gp100_preset_update_crc(preset);
        return GP100_DRUM_EVENT_PRESET_CHANGED;
    }
    if (decoded.kind == GP100_UI_CONTROL_ENCODER) {
        if (decoded.control > GP100_ENCODER_PARA) {
            return GP100_DRUM_EVENT_INVALID;
        }
        /* Tempo speeds up with a fast turn, like on Play. */
        unsigned steps = decoded.control == (uint8_t)GP100_DRUM_CONTROL_TEMPO && decoded.amount > 1u
                             ? decoded.amount : 1u;
        do {
            if (!gp100_drum_adjust_setting(
                    settings, (gp100_drum_control_t)decoded.control,
                    decoded.action == GP100_BUTTON_PRESS)) {
                return GP100_DRUM_EVENT_INVALID;
            }
        } while (--steps != 0u);
        return GP100_DRUM_EVENT_SETTINGS_CHANGED;
    }
    if (decoded.kind != GP100_UI_CONTROL_BUTTON ||
        (decoded.action != GP100_BUTTON_RELEASE &&
         decoded.action != GP100_BUTTON_REPEAT)) {
        return GP100_DRUM_EVENT_UNHANDLED;
    }
    if (decoded.control == GP100_BUTTON_FOOTSWITCH_MINUS ||
        decoded.control == GP100_BUTTON_FOOTSWITCH_PLUS) {
        gp100_play_action_result_t action;
        int16_t mode;

        if (decoded.action == GP100_BUTTON_REPEAT &&
            (!gp100_settings_get_i16(
                 settings, GP100_SETTINGS_FOOTSWITCH_MODE, &mode) ||
             mode != GP100_FOOTSWITCH_MODE_PATCH)) {
            return GP100_DRUM_EVENT_UNHANDLED;
        }

        action = gp100_play_footswitch(
            settings, preset, logical_preset,
            decoded.control == GP100_BUTTON_FOOTSWITCH_PLUS ? 1u : 0u);
        if (action == GP100_PLAY_ACTION_SELECT_PRESET) {
            return GP100_DRUM_EVENT_PRESET_SELECTED;
        }
        if (action == GP100_PLAY_ACTION_PRESET_CHANGED) {
            return GP100_DRUM_EVENT_PRESET_CHANGED;
        }
        if (action == GP100_PLAY_ACTION_UNCHANGED) {
            return GP100_DRUM_EVENT_UNHANDLED;
        }
        return GP100_DRUM_EVENT_INVALID;
    }
    if (decoded.action != GP100_BUTTON_RELEASE) {
        return GP100_DRUM_EVENT_UNHANDLED;
    }
    if (decoded.control == GP100_BUTTON_DRUM) {
        if (*drum_release_guard) {
            *drum_release_guard = false;
            return GP100_DRUM_EVENT_RELEASE_GUARDED;
        }
        (void)gp100_drum_toggle_playback(enabled);
        return GP100_DRUM_EVENT_PLAYBACK_TOGGLED;
    }
    if (decoded.control == GP100_BUTTON_PARA) {
        (void)gp100_drum_toggle_playback(enabled);
        return GP100_DRUM_EVENT_PLAYBACK_TOGGLED;
    }
    switch ((gp100_button_id_t)decoded.control) {
    case GP100_BUTTON_EXIT:
        target = GP100_UI_MODE_PLAY;
        break;
    case GP100_BUTTON_GLOBAL:
        target = GP100_UI_MODE_GLOBAL;
        break;
    case GP100_BUTTON_EDIT:
        target = GP100_UI_MODE_EDIT;
        break;
    case GP100_BUTTON_SAVE:
        target = GP100_UI_MODE_SAVE;
        break;
    default:
        return GP100_DRUM_EVENT_UNHANDLED;
    }
    menu->open = false;
    *next_mode = target;
    return GP100_DRUM_EVENT_MODE_CHANGED;
}

const char *gp100_drum_genre_name(uint16_t genre)
{
    return genre < GP100_DRUM_GENRE_COUNT ? genre_names[genre] : NULL;
}

const char *gp100_drum_style_name(uint16_t absolute_style)
{
    return absolute_style < GP100_DRUM_FACTORY_STYLE_COUNT
               ? style_names[absolute_style]
               : NULL;
}

bool gp100_drum_genre_window(uint16_t genre,
                                  uint16_t *first_genre,
                                  uint16_t *selected_row)
{
    if (genre >= GP100_DRUM_GENRE_COUNT || first_genre == NULL ||
        selected_row == NULL) {
        return false;
    }
    if (genre < 4u) {
        *first_genre = genre;
        *selected_row = 0u;
    } else {
        *first_genre = 4u;
        *selected_row = (uint16_t)(genre - 4u);
    }
    return true;
}

bool gp100_drum_screen_default_theme(
    gp100_drum_screen_theme_t *theme,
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
    theme->track_rgb565 = GP100_UI_TRACK;
    return true;
}

#define S(pixels) (0.85f * (pixels))
/* A drum with two sticks, about 50 x 37 pixels. */
static void draw_drum(const gp100_kit_t *k, float x, float y, uint16_t color, bool lit)
{
    const uint16_t dark = gp100_mix(color, k->bg, 130u), skin = lit ? k->fg : gp100_mix(k->muted, k->bg, 60u);
    gp100_round_box(k->c, x - S(24.0f), y - S(6.0f), S(48.0f), S(28.0f), S(9.0f), 0.0f, color, 255u);
    for (int i = -2; i <= 2; ++i)
        gp100_thick_line(k->c, x + (float)i * S(9.0f) - S(3.0f), y + S(5.0f), x + (float)i * S(9.0f) + S(3.0f), y + S(17.0f), 1.5f, dark, 255u);
    gp100_round_box(k->c, x - S(25.0f), y + S(15.0f), S(50.0f), S(5.0f), S(2.5f), 0.0f, dark, 255u);
    gp100_round_box(k->c, x - S(26.0f), y - S(11.0f), S(52.0f), S(13.0f), S(6.5f), 0.0f, dark, 255u);
    gp100_round_box(k->c, x - S(23.5f), y - S(10.0f), S(47.0f), S(9.0f), S(4.5f), 0.0f, skin, 255u);
    gp100_thick_line(k->c, x - S(28.0f), y - S(21.0f), x - S(7.0f), y - S(7.0f), 2.6f, k->muted, 255u);
    gp100_thick_line(k->c, x + S(28.0f), y - S(21.0f), x + S(7.0f), y - S(7.0f), 2.6f, k->muted, 255u);
    gp100_disc(k->c, x - S(7.0f), y - S(7.0f), 2.6f, k->fg, 255u);
    gp100_disc(k->c, x + S(7.0f), y - S(7.0f), 2.6f, k->fg, 255u);
}
#undef S

bool gp100_drum_screen_render(
    gp100_display_canvas_t *canvas,
    const gp100_drum_screen_snapshot_t *snapshot,
    const gp100_drum_screen_theme_t *theme)
{
    char tempo[8], volume[8];
    uint16_t colors[GP100_DRUM_GENRE_COUNT];

    if (canvas == NULL || theme == NULL || !snapshot_is_valid(snapshot) ||
        canvas->width < GP100_UI_LOGICAL_WIDTH ||
        canvas->height < GP100_UI_LOGICAL_HEIGHT) {
        return false;
    }
    const gp100_kit_t k = gp100_kit_begin(canvas);
    const uint16_t pink = GP100_UI_MODE_DRUM_COLOR;
    const bool counting = snapshot->count_in_beat >= 1u && snapshot->count_in_beat <= GP100_RHYTHM_COUNT_IN_MAX_BEATS;
    const bool lit = snapshot->enabled || counting;
    const char *state = counting ? "Count-in" : snapshot->waiting ? "Waiting" : snapshot->enabled ? "Playing" : "Off";

    (void)gp100_kit_text(&k, GP100_KIT_SMALL, 3, 10, state, 50, SMOOTH_LEFT, lit ? gp100_kit_ink(&k, pink) : k.muted);
    for (size_t i = 0u; i < GP100_DRUM_GENRE_COUNT; ++i) colors[i] = k.muted;
    gp100_kit_ticks(&k, 3, colors, NULL, GP100_DRUM_GENRE_COUNT, snapshot->genre);
    if (snapshot->genre > 0u)
        (void)gp100_kit_text(&k, GP100_KIT_SMALL, 3, 26, gp100_drum_genre_name((uint16_t)(snapshot->genre - 1u)), 52, SMOOTH_LEFT, k.muted);
    if (snapshot->genre + 1u < GP100_DRUM_GENRE_COUNT)
        (void)gp100_kit_text(&k, GP100_KIT_SMALL, 157, 26, gp100_drum_genre_name((uint16_t)(snapshot->genre + 1u)), 52, SMOOTH_RIGHT, k.muted);
    if (counting) {
        const char beat[2] = {(char)('0' + snapshot->count_in_beat % 10u), '\0'};
        (void)gp100_smooth_text(canvas, GP100_KIT_HUGE, 80, 16, beat, 40, SMOOTH_CENTER, gp100_kit_ink(&k, pink));
    } else {
        draw_drum(&k, 80.0f, 28.0f, lit ? gp100_kit_ink(&k, pink) : gp100_mix(k.muted, k.bg, 120u), lit);
    }
    if (snapshot->menu.open) {
        return gp100_loop_drums_menu_draw(canvas, &snapshot->menu, pink);
    }
    gp100_kit_name(&k, gp100_drum_genre_name(snapshot->genre), k.fg);

    const uint16_t bpm = snapshot->bpm_from_patch && snapshot->shown_tempo != 0u ? snapshot->shown_tempo : snapshot->tempo_bpm;
    (void)gp100_kit_number(tempo, bpm);
    (void)gp100_kit_number(volume, snapshot->volume);
    const gp100_kit_knob_t knobs[3] = {
        {GP100_KIT_CHOICE, "Style", gp100_drum_style_name(snapshot->absolute_style), 0.0f, 0u},
        {GP100_KIT_DIAL, !snapshot->bpm_from_patch ? "BPM" : snapshot->tempo_global ? "G BPM" : "Patch BPM", tempo,
         ((float)bpm - (float)GP100_RHYTHM_MIN_TEMPO_BPM) / (float)(GP100_RHYTHM_MAX_TEMPO_BPM - GP100_RHYTHM_MIN_TEMPO_BPM),
         snapshot->bpm_from_patch && snapshot->tempo_global ? GP100_UI_MODE_LOOPER_COLOR : 0u},
        {GP100_KIT_DIAL, "Volume", volume, (float)snapshot->volume / 99.0f, 0u}
    };
    gp100_kit_knobs(&k, knobs, pink, GP100_KIT_KNOBS);
    gp100_kit_hint(&k, snapshot->enabled ? "[PARA] stop  [EDIT] menu" : "[PARA] play  [EDIT] menu");
    return true;
}
