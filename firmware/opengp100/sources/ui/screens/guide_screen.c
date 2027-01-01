#include "guide_screen.h"

#include "ui/render/ui_kit.h"
#include "ui/ui_geometry.h"
#include "ui/ui_palette.h"

typedef struct guide_page {
    const char *title;
    struct {
        const char *key, *text;
    } rows[GP100_GUIDE_MAX_LINES];
} guide_page_t;

/* One row per button: what to press, and what it does. "[PARA]" is drawn as a button; {1} {2} {3} as three circles, the filled one
 * is the knob. A text is at most as wide as the screen leaves (test_guide_fits). */
static const guide_page_t pages[GP100_GUIDE_PAGE_COUNT] = {
    {"Basics", {{"[PARA] turn", "select"}, {"[PARA] press", "next page"}, {"[EDIT]", "change effect"},
                {"[EXIT]", "one step back"}, {"[GLOBAL] hold", "this guide"}, {"Knobs 1 2 3", "see screen"}}},
    {"Change effect", {{"[EDIT]", "open the list"}, {"[PARA] turn", "pick and hear it"}, {"{1}", "group"},
                       {"{2}", "effect"}, {"{3}", "preview on/off"}, {"[PARA] press", "keep it"}}},
    {"Signal chain", {{"[PARA] hold", "open, in Edit"}, {"[PARA] on +", "add an effect"}, {"{1}", "footswitch"},
                      {"{3}", "move the effect"}, {"[EDIT]", "menu: EXP, clear"}, {"[EXIT] twice", "drop new one"}}},
    {"Remove effect", {{"[EDIT] hold", "menu, in Edit"}, {"[PARA] turn", "to Remove"}, {"[PARA] press", "remove it"},
                       {"{2}", "undo at once"}, {"[EXIT]", "done"}}},
    {"Saving", {{"[SAVE]", "open"}, {"[PARA] turn", "pick the slot"}, {"{1}", "letter"}, {"{2}", "cursor"},
                {"[EDIT] hold", "delete letter"}, {"[SAVE]", "store it"}}},
    {"Footswitches", {{"[-] [+]", "preset or effect"}, {"[-] hold", "Patch / Stomp"}, {"[- +] tap", "tuner"},
                      {"[- +] hold", "looper"}, {"[GLOBAL]", "Momentary, Scene"}}},
    {"Loop + drums", {{"[-]", "record, play, dub"}, {"[+]", "stop, hold: undo"}, {"[SAVE]", "saved loops"},
                      {"[DRUM]", "drums on / off"}, {"[DRUM] hold", "drum screen"}, {"[EDIT]", "count-in, sync"}}},
    {"Knob lock", {{"[PARA] hold", "lock, in Play"}, {"[PARA] hold", "unlock again"}, {"[-] [+]", "still work"},
                   {"EXP", "still works"}}},
    {"Play", {{"[PARA] turn", "preset"}, {"[PARA] press", "edit"}, {"[PARA] hold", "lock the knobs"},
              {"[SAVE]", "store preset"}, {"[EXIT] hold", "phones / jacks"}, {"I/O", "Global > I/O"}}}
};

size_t gp100_guide_page_for_mode(gp100_ui_mode_t mode, bool picker_open)
{
    if (picker_open) {
        return 1u;
    }
    switch (mode) {
    case GP100_UI_MODE_PLAY: return 8u;
    case GP100_UI_MODE_EDIT: return 1u;
    case GP100_UI_MODE_CONSTRUCT: return 2u;
    case GP100_UI_MODE_SAVE: return 4u;
    case GP100_UI_MODE_DRUM:
    case GP100_UI_MODE_LOOPER: return 6u;
    default: return 0u;
    }
}

const char *gp100_guide_page_title(size_t page)
{
    return page < GP100_GUIDE_PAGE_COUNT ? pages[page].title : NULL;
}

const char *gp100_guide_page_line(size_t page, size_t index)
{
    return page < GP100_GUIDE_PAGE_COUNT && index < GP100_GUIDE_MAX_LINES ? pages[page].rows[index].text : NULL;
}

/* Draws the left side of a row, or with draw = false only measures it. */
static int draw_key(const gp100_kit_t *k, int x, int y, const char *key, bool draw)
{
    while (*key != '\0') {
        if (key[0] == '{') {
            if (draw) gp100_kit_knob_mark(k, x, y + 2, (size_t)(key[1] - '1'), GP100_UI_ACCENT);
            x += 19;
            key += 3;
            continue;
        }
        char word[16];
        size_t length = 0u;
        const bool button = *key == '[';
        if (button) ++key;
        while (*key != '\0' && *key != (button ? ']' : '[') && *key != '{' && length + 1u < sizeof(word)) word[length++] = *key++;
        if (button && *key == ']') ++key;
        word[length] = '\0';
        const int width = gp100_smooth_width(GP100_KIT_SMALL, word);
        if (draw && button) gp100_round_box(k->c, (float)x, (float)y - 2.0f, (float)(width + 7), 13.0f, 3.0f, 0.0f, k->faint, 255u);
        if (draw) (void)gp100_smooth_text(k->c, GP100_KIT_SMALL, button ? x + 4 : x, y, word, 80, SMOOTH_LEFT,
                                          button ? k->fg : gp100_kit_ink(k, GP100_UI_ACCENT));
        x += width + (button ? 7 : 0);
    }
    return x;
}

/* Where the right side of a page begins: behind its widest left side. */
static int text_left(const gp100_kit_t *k, const guide_page_t *page)
{
    int left = 0;
    for (size_t i = 0u; i < GP100_GUIDE_MAX_LINES && page->rows[i].key != NULL; ++i) {
        const int end = draw_key(k, 4, 0, page->rows[i].key, false) + 5;
        left = end > left ? end : left;
    }
    return left;
}

bool gp100_guide_page_fits(size_t page)
{
    const gp100_kit_t k = {0};
    if (page >= GP100_GUIDE_PAGE_COUNT) return false;
    const int room = (int)GP100_UI_LOGICAL_WIDTH - 2 - text_left(&k, &pages[page]);
    for (size_t i = 0u; i < GP100_GUIDE_MAX_LINES && pages[page].rows[i].key != NULL; ++i)
        if (gp100_smooth_width(GP100_KIT_SMALL, pages[page].rows[i].text) > room) return false;
    return true;
}

bool gp100_guide_screen_render(gp100_display_canvas_t *canvas, size_t page)
{
    char counter[] = "1/9";

    _Static_assert(GP100_GUIDE_PAGE_COUNT == 9u, "the counter has one digit");
    if (canvas == NULL ||
        page >= GP100_GUIDE_PAGE_COUNT || canvas->width < GP100_UI_LOGICAL_WIDTH ||
        canvas->height < GP100_UI_LOGICAL_HEIGHT) {
        return false;
    }
    counter[0] = (char)('1' + page);
    const gp100_kit_t k = gp100_kit_begin(canvas);
    const guide_page_t *shown = &pages[page];
    size_t count = 0u;
    while (count < GP100_GUIDE_MAX_LINES && shown->rows[count].key != NULL) ++count;
    const int left = text_left(&k, shown), room = (int)GP100_UI_LOGICAL_WIDTH - 2 - left;
    const int step = count > 5u ? 15 : 17;
    /* One size for the whole page. */
    const gp100_smooth_font_t *font = GP100_KIT_TEXT;
    for (size_t i = 0u; i < count; ++i)
        if (gp100_smooth_width(font, shown->rows[i].text) > room) font = GP100_KIT_SMALL;
    (void)gp100_smooth_text(canvas, GP100_KIT_MEDIUM, 4, 5, shown->title, 130, SMOOTH_LEFT, gp100_kit_ink(&k, GP100_UI_ACCENT));
    gp100_kit_header(&k, NULL, NULL, false, counter, GP100_UI_MODE_GLOBAL_COLOR);
    for (size_t i = 0u; i < count; ++i) {
        const int y = 25 + (int)i * step;
        if (i % 2u == 0u) gp100_round_box(canvas, 2.0f, (float)y - 3.0f, 156.0f, (float)step, 4.0f, 0.0f, gp100_mix(k.bg, k.panel, 150u), 255u);
        (void)draw_key(&k, 4, y, shown->rows[i].key, true);
        (void)gp100_smooth_text(canvas, font, left, y + 8 - font->cap_height, shown->rows[i].text, room, SMOOTH_LEFT, k.fg);
    }
    gp100_kit_hint(&k, "[PARA] next page  [EXIT] back");
    return true;
}
