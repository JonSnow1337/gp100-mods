/* The parts all screens are made of (ui/render/ui_kit.c), also in a light theme. */
#include "tests/ui/ui_test.h"
#include "ui/render/setting_icons.h"
#include "ui/ui_palette.h"

#undef NDEBUG
#include <assert.h>
#include <string.h>

static uint16_t pixels[GP100_UI_LOGICAL_WIDTH * GP100_UI_LOGICAL_HEIGHT], before[GP100_UI_LOGICAL_WIDTH * GP100_UI_LOGICAL_HEIGHT];
static gp100_display_canvas_t canvas;

static void test_text(void)
{
    const gp100_kit_t k = gp100_kit_begin(&canvas);
    assert(ui_count(pixels, 0, 0, 160, 128, k.bg) == 160 * 128);
    assert(gp100_smooth_width(GP100_KIT_SMALL, "") == 0 && gp100_smooth_width(GP100_KIT_SMALL, "WW") == 2 * gp100_smooth_width(GP100_KIT_SMALL, "W"));
    /* Too long: cut, and never wider than asked for. */
    const int width = gp100_smooth_text(&canvas, GP100_KIT_MEDIUM, 10, 40, "A name that cannot fit in here", 50, SMOOTH_LEFT, k.fg);
    assert(width <= 50 && width > 30);
    memcpy(before, pixels, sizeof(before));
    (void)gp100_kit_begin(&canvas);
    assert(ui_changed(pixels, before, 62, 30, 98, 40) == 0 && ui_changed(pixels, before, 10, 36, 50, 20) > 50);
    /* Characters a font does not have, and text at and over every edge. */
    (void)gp100_smooth_text(&canvas, GP100_KIT_HUGE, 80, 40, "xyz\xc3\xa4", 100, SMOOTH_CENTER, k.fg);
    (void)gp100_smooth_text(&canvas, GP100_KIT_SMALL, 80, 40, "\xc3\xa4\x01\x7f", 100, SMOOTH_CENTER, k.fg);
    (void)gp100_smooth_text(&canvas, GP100_KIT_BIG, -20, -5, "Edge", 100, SMOOTH_LEFT, k.fg);
    (void)gp100_smooth_text(&canvas, GP100_KIT_BIG, 150, 122, "Edge", 100, SMOOTH_LEFT, k.fg);
}

static void test_knobs(void)
{
    for (int low = 0; low < 2; ++low) {
        int lit = -1;
        for (int step = 0; step <= 4; ++step) {        /* the dial fills up; a value out of range stays inside */
            const gp100_kit_t k = gp100_kit_begin(&canvas);
            const float ratio[] = {-1.0f, 0.25f, 0.5f, 1.0f, 7.0f};
            const gp100_kit_knob_t knobs[3] = {{GP100_KIT_NONE, NULL, NULL, 0.0f, 0u}, {GP100_KIT_DIAL, "Gain", "40", ratio[step], 0u},
                                               {GP100_KIT_NONE, NULL, NULL, 0.0f, 0u}};
            gp100_kit_knobs(&k, knobs, GP100_UI_ACCENT, low != 0 ? 99 : 81, low != 0 ? 15 : 14, low != 0 ? 116 : 99);
            const int now = ui_count(pixels, 60, 62, 40, 54, GP100_UI_ACCENT);   /* the whole ring, high or low */
            assert(step == 0 ? now == 0 : step == 4 ? now == lit : now > lit);
            assert(ui_count(pixels, 0, 0, 50, 128, k.bg) == 50 * 128 && ui_count(pixels, 110, 0, 50, 128, k.bg) == 50 * 128);
            lit = now;
        }
    }
    const gp100_kit_t k = gp100_kit_begin(&canvas);
    const gp100_kit_knob_t knobs[3] = {{GP100_KIT_SWITCH, "On", "ON", 1.0f, 0u}, {GP100_KIT_SWITCH, "Off", "OFF", 0.0f, 0u},
                                       {GP100_KIT_CHOICE, "Mode", "A very long word here", 0.0f, 0u}};
    gp100_kit_knobs(&k, knobs, GP100_UI_ACCENT, GP100_KIT_KNOBS);
    assert(ui_count(pixels, 10, 72, 34, 20, GP100_UI_ACCENT) > 100 && ui_count(pixels, 63, 72, 34, 20, GP100_UI_ACCENT) == 0);
}

static void test_hint(void)
{
    const gp100_kit_t k = gp100_kit_begin(&canvas);
    gp100_kit_hint(&k, "[PARA] keep  [EXIT] cancel");
    assert(ui_count(pixels, 0, 114, 160, 14, k.faint) > 200);
    gp100_kit_hint(&k, NULL);
    gp100_kit_hint(&k, "");
    gp100_kit_hint(&k, "[");
    gp100_kit_hint(&k, "[open");
    /* What does not fit is left out. */
    gp100_kit_hint(&k, "[A LONG BUTTON] with a long text  [ANOTHER BUTTON] and more text behind it  [THIRD] end");
}

static void test_list(void)
{
    static const char *const names[6] = {"One", "Two", "Three", "Four", "Five", "Six"};
    static const char *const values[6] = {"1", "2", NULL, "A value that is much too long for its row", "5", "6"};
    for (size_t count = 1u; count <= 6u; ++count) {
        for (size_t selected = 0u; selected < count; ++selected) {
            const gp100_kit_t k = gp100_kit_begin(&canvas);
            const gp100_kit_list_t list = {.title = count < 6u ? "Title" : NULL, .names = names, .values = values, .count = count,
                                           .selected = selected, .help = "Help", .accent = GP100_UI_ACCENT, .idle = 2u};
            gp100_kit_list(&k, &list);
            assert(ui_count(pixels, 8, 14, 144, 100, GP100_UI_ACCENT) > 1000);
            assert(ui_count(pixels, 0, 0, 160, 13, k.bg) == 160 * 13);      /* the header stays */
        }
    }
}

static void test_pictures(void)
{
    const gp100_kit_t k = gp100_kit_begin(&canvas);
    for (int icon = GP100_ICON_JACK; icon <= GP100_ICON_CAR; ++icon) {
        (void)gp100_kit_begin(&canvas);
        gp100_setting_icon_draw(&k, (gp100_setting_icon_t)icon, 80.0f, 43.0f, 1.0f, GP100_UI_ACCENT, k.fg, k.bg);
        const int now = 160 * 128 - ui_count(pixels, 0, 0, 160, 128, k.bg);
        assert(now > 200 && (icon == 0 || ui_changed(pixels, before, 50, 14, 60, 60) > 100));       /* each its own */
        assert(160 * 128 - ui_count(pixels, 54, 17, 52, 52, k.bg) == 160 * 128 - 52 * 52 + now);    /* and inside its place */
        memcpy(before, pixels, sizeof(before));
    }
    /* The glow is strongest in the middle and ends inside its radius. */
    (void)gp100_kit_begin(&canvas);
    gp100_kit_glow(&k, 80, 60, 40, 20, GP100_UI_ACCENT, 100u);
    assert(pixels[60u * 160u + 80u] != k.bg && ui_count(pixels, 0, 0, 39, 128, k.bg) == 39 * 128 && ui_count(pixels, 0, 82, 160, 40, k.bg) == 160 * 40);
    gp100_kit_glow(&k, 0, 0, 300, 300, GP100_UI_ACCENT, 255u);
}

int main(void)
{
    assert(gp100_display_canvas_init(&canvas, pixels, GP100_UI_LOGICAL_WIDTH, GP100_UI_LOGICAL_HEIGHT, GP100_UI_LOGICAL_WIDTH));
    test_text();
    test_knobs();
    test_hint();
    test_list();
    test_pictures();
    assert(!gp100_kit_over(&canvas).light);
    /* Dark text on a light screen: bright colors get darker, dark ones stay. */
    const uint16_t accent = GP100_UI_ACCENT;
    gp100_ui_colors[GP100_UI_COLOR_BACKGROUND] = GP100_UI_RGB565(248, 244, 232);
    const gp100_kit_t k = gp100_kit_begin(&canvas);
    assert(k.light && k.bg == GP100_UI_BACKGROUND && gp100_kit_ink(&k, accent) != accent && gp100_kit_ink(&k, 0x0800u) == 0x0800u);
    test_text();
    test_hint();
    return 0;
}
