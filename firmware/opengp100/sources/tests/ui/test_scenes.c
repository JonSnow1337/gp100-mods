/* Scenes (#60): presets that belong to one song, and footswitch mode Scene, which goes through them. */
#include "app/firmware_runtime.h"
#include "assets/ui/development_font.h"
#include "storage/preset_order.h"
#include "ui/firmware_renderer.h"
#include "ui/screens/looper_screen.h"
#include "ui/screens/play_screen.h"
#include "ui/ui_runtime.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } } while (0)

#define MINUS GP100_BUTTON_FOOTSWITCH_MINUS
#define PLUS GP100_BUTTON_FOOTSWITCH_PLUS

static gp100_preset_order_t order;

static void plain_order(void)
{
    memset(&order, 0, sizeof(order));
    for (uint16_t i = 0u; i < GP100_USER_PRESETS; ++i) order.slots[i] = (uint8_t)i;
}

static bool link(uint8_t a, uint8_t b, uint8_t c)
{
    const uint8_t song[GP100_SONG_SCENES] = {a, b, c};
    return gp100_preset_order_set_song(&order, song);
}

static bool song_is(uint16_t position, uint16_t home, uint16_t count, uint8_t a, uint8_t b, uint8_t c)
{
    const uint8_t want[GP100_SONG_SCENES] = {a, b, c};
    uint8_t song[GP100_SONG_SCENES];
    return gp100_preset_order_song(&order, position, home, song) == count && memcmp(song, want, count) == 0;
}

static int test_songs(void)
{
    enum { any = GP100_USER_PRESETS };
    plain_order();
    CHECK(song_is(0u, any, 1u, 0u, 0u, 0u) && song_is(197u, any, 1u, 197u, 0u, 0u) && gp100_preset_order_songs(&order, 0u, NULL, 0u) == 0u);
    /* Scenes can be anywhere, and keep the order they were given. */
    CHECK(link(197u, 1u, 39u));
    CHECK(song_is(197u, any, 3u, 197u, 1u, 39u) && song_is(1u, any, 3u, 197u, 1u, 39u) && song_is(39u, any, 3u, 197u, 1u, 39u) && song_is(2u, any, 1u, 2u, 0u, 0u));
    /* One preset in several songs: the one asked for, else its own, else the first. */
    CHECK(link(5u, 39u, GP100_NO_SCENE) && link(1u, 39u, 7u));
    CHECK(song_is(39u, 5u, 2u, 5u, 39u, 0u) && song_is(39u, 197u, 3u, 197u, 1u, 39u) && song_is(39u, any, 3u, 1u, 39u, 7u) && song_is(39u, 2u, 3u, 1u, 39u, 7u));
    CHECK(song_is(1u, any, 3u, 1u, 39u, 7u) && song_is(1u, 197u, 3u, 197u, 1u, 39u));
    for (uint16_t i = 0u; i < GP100_USER_PRESETS; ++i) CHECK(order.slots[i] == i);      /* nothing moved */
    CHECK(link(1u, GP100_NO_SCENE, GP100_NO_SCENE) && song_is(7u, any, 1u, 7u, 0u, 0u) && song_is(39u, any, 2u, 5u, 39u, 0u));
    CHECK(!link(GP100_USER_PRESETS, 1u, GP100_NO_SCENE) && !link(3u, 3u, GP100_NO_SCENE) && !link(3u, 4u, 4u) && !link(GP100_NO_SCENE, 1u, 2u));
    /* The shortcuts lead to the same presets when those move. */
    CHECK(gp100_preset_order_move(&order, 39u, 0u) && song_is(0u, any, 2u, 6u, 0u, 0u) && song_is(197u, any, 3u, 197u, 2u, 0u));
    /* The list for the computer, in pages. */
    plain_order();
    for (uint8_t i = 0u; i < 50u; ++i) CHECK(link(i, 197u, GP100_NO_SCENE));
    uint8_t songs[40][GP100_SONG_SCENES];
    CHECK(gp100_preset_order_songs(&order, 0u, songs, 40u) == 50u && songs[39][0] == 39u && songs[39][1] == 197u && songs[39][2] == GP100_NO_SCENE);
    CHECK(gp100_preset_order_songs(&order, 40u, songs, 40u) == 50u && songs[0][0] == 40u && songs[9][0] == 49u);
    return 0;
}

static uint16_t reader(uint16_t position, uint16_t home, uint8_t positions[GP100_SONG_SCENES])
{
    return gp100_preset_order_song(&order, position, home, positions);
}

static gp100_settings_record_t settings;
static gp100_preset_record_t preset;

static int16_t mode_setting(void)
{
    int16_t value = -1;
    (void)gp100_settings_get_i16(&settings, GP100_SETTINGS_FOOTSWITCH_MODE, &value);
    return value;
}

static int prepare(gp100_footswitch_mode_t mode)
{
    CHECK(gp100_make_development_preset(&preset, "Verse"));
    CHECK(gp100_make_development_settings(&settings));
    CHECK(gp100_settings_set_i16(&settings, GP100_SETTINGS_FOOTSWITCH_MODE, (int16_t)mode));
    gp100_settings_update_crc(&settings);
    plain_order();
    (void)link(5u, 197u, 196u);                              /* a song of three, all others stand alone */
    gp100_play_set_song_reader(reader);
    gp100_play_forget_song();
    return 0;
}

static int test_footswitches(void)
{
    uint16_t at = 5u;
    CHECK(prepare(GP100_FOOTSWITCH_MODE_SCENE) == 0);
    static const struct { uint8_t footswitch; uint16_t then; } steps[] = {{1u, 197u}, {1u, 196u}, {1u, 5u}, {0u, 196u}, {0u, 197u}, {0u, 5u}};
    for (size_t i = 0u; i < sizeof(steps) / sizeof(steps[0]); ++i) {
        CHECK(gp100_play_footswitch(&settings, &preset, &at, steps[i].footswitch) == GP100_PLAY_ACTION_SELECT_PRESET);
        CHECK(at == steps[i].then);
    }
    /* A preset without scenes is left as in Patch. */
    at = 8u;
    CHECK(gp100_play_footswitch(&settings, &preset, &at, 1u) == GP100_PLAY_ACTION_SELECT_PRESET && at == 9u);
    CHECK(gp100_play_footswitch(&settings, &preset, &at, 0u) == GP100_PLAY_ACTION_SELECT_PRESET && at == 8u);
    /* Presets go by one after the other, scenes too. */
    CHECK(gp100_play_adjacent_preset(0u, false) == 197u && gp100_play_adjacent_preset(197u, true) == 0u && gp100_play_adjacent_preset(196u, true) == 197u);
    /* 196 is also a scene of 2: the footswitches stay in the song they are in, also after a look at Patch mode ... */
    CHECK(link(2u, 196u, GP100_NO_SCENE));
    gp100_play_forget_song();
    at = 5u;
    for (unsigned i = 0u; i < 2u; ++i) CHECK(gp100_play_footswitch(&settings, &preset, &at, 1u) == GP100_PLAY_ACTION_SELECT_PRESET);
    CHECK(at == 196u);
    uint8_t song[GP100_SONG_SCENES];
    gp100_play_outside_scenes(196u);
    CHECK(gp100_play_song(196u, song) == 3u && song[0] == 5u);
    /* ... and not when another preset played there. */
    gp100_play_outside_scenes(195u);
    CHECK(gp100_play_song(196u, song) == 2u && song[0] == 2u);
    gp100_play_forget_song();
    /* Without a reader every preset stands alone. */
    gp100_play_set_song_reader(NULL);
    at = 5u;
    CHECK(gp100_play_footswitch(&settings, &preset, &at, 1u) == GP100_PLAY_ACTION_SELECT_PRESET && at == 6u);
    CHECK(gp100_play_adjacent_preset(0u, false) == 197u);
    return 0;
}

static int test_hold_goes_to_patch_and_back(void)
{
    bool tap = false;
    uint32_t taps = 0u, last = 0u;
    CHECK(prepare(GP100_FOOTSWITCH_MODE_SCENE) == 0);
    for (unsigned footswitch = 0u; footswitch < 2u; ++footswitch) {
        CHECK(gp100_play_footswitch_hold(&settings, &tap, &taps, &last, footswitch, 0u) == GP100_PLAY_ACTION_SETTINGS_CHANGED);
        CHECK(mode_setting() == GP100_FOOTSWITCH_MODE_PATCH && gp100_settings_validate(&settings));
        CHECK(gp100_play_footswitch_hold(&settings, &tap, &taps, &last, footswitch, 0u) == GP100_PLAY_ACTION_SETTINGS_CHANGED);
        CHECK(mode_setting() == GP100_FOOTSWITCH_MODE_SCENE);
    }
    /* Patch reached from Stomp goes to Stomp again, as before. */
    CHECK(prepare(GP100_FOOTSWITCH_MODE_STOMP) == 0);
    CHECK(gp100_play_footswitch_hold(&settings, &tap, &taps, &last, 1u, 0u) == GP100_PLAY_ACTION_SETTINGS_CHANGED);
    CHECK(mode_setting() == GP100_FOOTSWITCH_MODE_PATCH);
    CHECK(gp100_play_footswitch_hold(&settings, &tap, &taps, &last, 1u, 0u) == GP100_PLAY_ACTION_SETTINGS_CHANGED);
    CHECK(mode_setting() == GP100_FOOTSWITCH_MODE_STOMP);
    return 0;
}

static int test_the_setting_is_kept(void)
{
    CHECK(prepare(GP100_FOOTSWITCH_MODE_SCENE) == 0);
    (void)gp100_settings_normalize(&settings, 9u);
    CHECK(mode_setting() == GP100_FOOTSWITCH_MODE_SCENE);
    CHECK(gp100_settings_set_i16(&settings, GP100_SETTINGS_FOOTSWITCH_MODE, 4));
    gp100_settings_update_crc(&settings);
    CHECK((gp100_settings_normalize(&settings, 9u) & GP100_SETTINGS_REPAIR_FOOTSWITCH) != 0u);
    CHECK(mode_setting() == GP100_FOOTSWITCH_MODE_PATCH);
    return 0;
}

static gp100_ui_runtime_t ui;
static gp100_looper_engine_t looper;
static int32_t looper_storage[1024];
static uint32_t updates;

static bool send(gp100_button_id_t button, gp100_button_action_t action)
{
    const gp100_event_t event = {.code = gp100_button_event_code(button, action)};
    return gp100_ui_runtime_handle_event(&ui, &preset, &settings, &looper, &event, &updates);
}

static int test_on_the_play_screen(void)
{
    CHECK(prepare(GP100_FOOTSWITCH_MODE_SCENE) == 0);
    CHECK(gp100_looper_init(&looper, looper_storage, sizeof(looper_storage) / sizeof(looper_storage[0]),
                            GP100_LOOPER_PRE_EFFECTS, 90u, 80u));
    CHECK(gp100_ui_runtime_init(&ui, GP100_UI_MODE_PLAY, 196u, false, true, &preset, &settings));
    CHECK(send(PLUS, GP100_BUTTON_PRESS));
    CHECK(send(PLUS, GP100_BUTTON_RELEASE));
    CHECK(ui.logical_preset == 5u && (updates & GP100_UI_UPDATE_PRESET_LOAD) != 0u);
    CHECK(send(MINUS, GP100_BUTTON_PRESS));
    CHECK(send(MINUS, GP100_BUTTON_RELEASE));
    CHECK(ui.logical_preset == 196u);
    CHECK(send(MINUS, GP100_BUTTON_PRESS));
    CHECK(send(MINUS, GP100_BUTTON_HOLD));                          /* to Patch; letting go changes nothing more */
    CHECK(mode_setting() == GP100_FOOTSWITCH_MODE_PATCH);
    CHECK(send(MINUS, GP100_BUTTON_RELEASE));
    CHECK(ui.logical_preset == 196u);
    return 0;
}

static unsigned asked;

static void names(uint16_t position, char name[GP100_PRESET_NAME_SIZE + 1u])
{
    asked |= position == 5u ? 1u : position == 197u ? 2u : position == 196u ? 4u : 8u;
    (void)snprintf(name, GP100_PRESET_NAME_SIZE + 1u, "Scene %u", (unsigned)position);
}

static uint16_t pixels[GP100_UI_LOGICAL_WIDTH * GP100_UI_LOGICAL_HEIGHT];
static uint16_t first_shot[GP100_UI_LOGICAL_WIDTH * GP100_UI_LOGICAL_HEIGHT];

static int draw(uint16_t position, gp100_footswitch_mode_t mode)
{
    static const gp100_firmware_render_context_t context = {
        "development", "Destination", "GP-100", "reference board", 440, 2048, 0u, names,
    };
    const gp100_bitmap_font_t *font = gp100_development_font_5x7();
    gp100_firmware_renderer_t renderer;
    static gp100_firmware_runtime_t runtime;
    static int32_t storage[128];
    gp100_display_canvas_t canvas;

    CHECK(prepare(mode) == 0);
    CHECK(gp100_display_canvas_init(&canvas, pixels, GP100_UI_LOGICAL_WIDTH, GP100_UI_LOGICAL_HEIGHT,
                                    GP100_UI_LOGICAL_WIDTH));
    CHECK(gp100_firmware_renderer_init_with_fonts(&renderer, gp100_development_font_10x14(), font, font));
    CHECK(gp100_firmware_runtime_init(&runtime, position, &preset, &settings, storage, 128u, 0u, 239u));
    memset(pixels, 0xa5, sizeof(pixels));
    asked = 0u;
    CHECK(gp100_firmware_renderer_render(&renderer, &canvas, &runtime, &context));
    return 0;
}

static int test_the_screen_shows_the_scenes(void)
{
    CHECK(draw(5u, GP100_FOOTSWITCH_MODE_SCENE) == 0);
    CHECK((asked & 7u) == 6u);                               /* the other two names; the playing one is already there */
    memcpy(first_shot, pixels, sizeof(pixels));
    CHECK(draw(197u, GP100_FOOTSWITCH_MODE_SCENE) == 0);
    CHECK((asked & 7u) == 5u && memcmp(first_shot, pixels, sizeof(pixels)) != 0);
    /* A preset without scenes looks as in Patch. */
    CHECK(draw(8u, GP100_FOOTSWITCH_MODE_SCENE) == 0);
    memcpy(first_shot, pixels, sizeof(pixels));
    CHECK(draw(8u, GP100_FOOTSWITCH_MODE_PATCH) == 0);
    CHECK(memcmp(first_shot, pixels, sizeof(pixels)) == 0);
    return 0;
}

int main(void)
{
    if (test_songs() || test_footswitches() || test_hold_goes_to_patch_and_back() ||
        test_the_setting_is_kept() || test_on_the_play_screen() || test_the_screen_shows_the_scenes()) return 1;
    puts("scenes ok");
    return 0;
}
