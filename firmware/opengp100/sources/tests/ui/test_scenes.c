/* Scenes (#60): presets of one song one below the other, and footswitch mode Scene, which goes through them. */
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

/* "0110..." : the digit at a position says whether the preset there is a scene of the one above. */
static void set_marks(const char *text)
{
    uint8_t marks[GP100_SCENE_MARK_BYTES] = {0};
    for (size_t i = 0u; text[i] != '\0'; ++i)
        if (text[i] == '1') marks[i / 8u] |= (uint8_t)(1u << (i % 8u));
    gp100_preset_order_set_scene_marks(&order, marks);
}

static bool marks_are(const char *text)
{
    uint8_t marks[GP100_SCENE_MARK_BYTES];
    gp100_preset_order_scene_marks(&order, marks);
    for (size_t i = 0u; i < GP100_USER_PRESETS; ++i) {
        const bool want = i < strlen(text) && text[i] == '1';
        if (((marks[i / 8u] >> (i % 8u) & 1u) != 0u) != want) return false;
    }
    return true;
}

static bool slots_are(const uint8_t *first, size_t count)
{
    for (size_t i = 0u; i < GP100_USER_PRESETS; ++i)
        if (order.slots[i] != (i < count ? first[i] : i)) return false;
    return true;
}

static bool song_is(uint16_t position, uint16_t first, uint16_t count)
{
    uint16_t a = 0u, b = 0u;
    gp100_preset_order_song(&order, position, &a, &b);
    return a == first && b == count;
}

static int test_songs_and_marks(void)
{
    plain_order();
    CHECK(song_is(0u, 0u, 1u) && song_is(197u, 197u, 1u) && marks_are(""));
    set_marks("0110");
    CHECK(song_is(0u, 0u, 3u) && song_is(1u, 0u, 3u) && song_is(2u, 0u, 3u) && song_is(3u, 3u, 1u));
    /* The first preset has nothing above it; after three a new song begins. */
    set_marks("1");
    CHECK(marks_are("") && song_is(0u, 0u, 1u));
    set_marks("0111111");
    CHECK(marks_are("0110110") && song_is(2u, 0u, 3u) && song_is(3u, 3u, 3u) && song_is(6u, 6u, 1u));
    plain_order();
    uint8_t all[GP100_SCENE_MARK_BYTES];
    memset(all, 0xff, sizeof(all));
    gp100_preset_order_set_scene_marks(&order, all);
    CHECK(song_is(197u, 195u, 3u) && song_is(195u, 195u, 3u));
    /* A mark belongs to the preset, not to the place. */
    plain_order();
    set_marks("01");
    CHECK(gp100_preset_order_move(&order, 1u, 5u));
    CHECK(marks_are("000001") && song_is(5u, 4u, 2u));
    return 0;
}

static int test_move_by_hand(void)
{
    uint16_t landed = 999u;

    /* A song takes its scenes along, down and up. */
    plain_order();
    set_marks("011");
    CHECK(gp100_preset_order_move_song(&order, 0u, 4u, &landed));
    static const uint8_t down[] = {3u, 4u, 0u, 1u, 2u};
    CHECK(landed == 2u && slots_are(down, 5u) && marks_are("00011") && song_is(2u, 2u, 3u));
    CHECK(gp100_preset_order_move_song(&order, 2u, 0u, &landed));
    CHECK(landed == 0u && slots_are(down, 0u) && marks_are("011"));

    /* Inside its song the presets change places. */
    CHECK(gp100_preset_order_move_song(&order, 2u, 1u, &landed));
    static const uint8_t swapped[] = {0u, 2u, 1u};
    CHECK(landed == 1u && slots_are(swapped, 3u) && marks_are("011"));
    CHECK(gp100_preset_order_move_song(&order, 0u, 1u, &landed));
    static const uint8_t first_down[] = {2u, 0u, 1u};
    CHECK(landed == 1u && slots_are(first_down, 3u) && marks_are("011"));

    /* A scene that leaves is a preset of its own. */
    plain_order();
    set_marks("011");
    CHECK(gp100_preset_order_move_song(&order, 1u, 5u, &landed));
    static const uint8_t left[] = {0u, 2u, 3u, 4u, 5u, 1u};
    CHECK(landed == 5u && slots_are(left, 6u) && marks_are("01") && song_is(5u, 5u, 1u));

    /* Nothing lands between the scenes of another song. */
    plain_order();
    set_marks("00011");                                      /* the song of presets 2, 3, 4 */
    CHECK(gp100_preset_order_move_song(&order, 0u, 3u, &landed));
    static const uint8_t past[] = {1u, 2u, 3u, 4u, 0u};
    CHECK(landed == 4u && slots_are(past, 5u) && marks_are("0011"));
    CHECK(gp100_preset_order_move_song(&order, 4u, 2u, &landed));
    static const uint8_t before[] = {1u, 0u, 2u, 3u, 4u};
    CHECK(landed == 1u && slots_are(before, 5u) && marks_are("00011"));

    /* The end of the list. */
    plain_order();
    set_marks("011");
    CHECK(gp100_preset_order_move_song(&order, 0u, 197u, &landed));
    CHECK(landed == 195u && order.slots[195] == 0u && order.slots[197] == 2u && song_is(197u, 195u, 3u) && song_is(0u, 0u, 1u));
    CHECK(!gp100_preset_order_move_song(&order, GP100_USER_PRESETS, 0u, &landed));
    CHECK(!gp100_preset_order_move_song(&order, 0u, GP100_USER_PRESETS, &landed));
    CHECK(!gp100_preset_order_move_song(&order, 0u, 1u, NULL));
    return 0;
}

static void reader(uint16_t position, uint16_t *first, uint16_t *count)
{
    gp100_preset_order_song(&order, position, first, count);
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
    set_marks("00000011");                                   /* presets 5, 6, 7 are a song, 8 and on stand alone */
    gp100_play_set_song_reader(reader);
    return 0;
}

static int test_footswitches(void)
{
    uint16_t at = 5u;
    CHECK(prepare(GP100_FOOTSWITCH_MODE_SCENE) == 0);
    static const struct { uint8_t footswitch; uint16_t then; } steps[] = {{1u, 6u}, {1u, 7u}, {1u, 5u}, {0u, 7u}, {0u, 6u}, {0u, 5u}};
    for (size_t i = 0u; i < sizeof(steps) / sizeof(steps[0]); ++i) {
        CHECK(gp100_play_footswitch(&settings, &preset, &at, steps[i].footswitch) == GP100_PLAY_ACTION_SELECT_PRESET);
        CHECK(at == steps[i].then);
    }
    /* A preset without scenes is left as in Patch. */
    at = 8u;
    CHECK(gp100_play_footswitch(&settings, &preset, &at, 1u) == GP100_PLAY_ACTION_SELECT_PRESET && at == 9u);
    CHECK(gp100_play_footswitch(&settings, &preset, &at, 0u) == GP100_PLAY_ACTION_SELECT_PRESET && at == 8u);
    /* Without a reader every preset stands alone. */
    gp100_play_set_song_reader(NULL);
    at = 5u;
    CHECK(gp100_play_footswitch(&settings, &preset, &at, 1u) == GP100_PLAY_ACTION_SELECT_PRESET && at == 6u);
    CHECK(gp100_play_footswitch(&settings, &preset, &at, 1u) == GP100_PLAY_ACTION_SELECT_PRESET && at == 7u);
    CHECK(gp100_play_footswitch(&settings, &preset, &at, 1u) == GP100_PLAY_ACTION_SELECT_PRESET && at == 8u);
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
    CHECK(gp100_ui_runtime_init(&ui, GP100_UI_MODE_PLAY, 7u, false, true, &preset, &settings));
    CHECK(send(PLUS, GP100_BUTTON_PRESS));
    CHECK(send(PLUS, GP100_BUTTON_RELEASE));
    CHECK(ui.logical_preset == 5u && (updates & GP100_UI_UPDATE_PRESET_LOAD) != 0u);
    CHECK(send(MINUS, GP100_BUTTON_PRESS));
    CHECK(send(MINUS, GP100_BUTTON_RELEASE));
    CHECK(ui.logical_preset == 7u);
    CHECK(send(MINUS, GP100_BUTTON_PRESS));
    CHECK(send(MINUS, GP100_BUTTON_HOLD));                          /* to Patch; letting go changes nothing more */
    CHECK(mode_setting() == GP100_FOOTSWITCH_MODE_PATCH);
    CHECK(send(MINUS, GP100_BUTTON_RELEASE));
    CHECK(ui.logical_preset == 7u);
    return 0;
}

static unsigned asked;

static void names(uint16_t position, char name[GP100_PRESET_NAME_SIZE + 1u])
{
    asked |= 1u << (position - 5u);
    (void)snprintf(name, GP100_PRESET_NAME_SIZE + 1u, "Scene %u", (unsigned)(position - 4u));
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
    CHECK(draw(6u, GP100_FOOTSWITCH_MODE_SCENE) == 0);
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
    if (test_songs_and_marks() || test_move_by_hand() || test_footswitches() || test_hold_goes_to_patch_and_back() ||
        test_the_setting_is_kept() || test_on_the_play_screen() || test_the_screen_shows_the_scenes()) return 1;
    puts("scenes ok");
    return 0;
}
