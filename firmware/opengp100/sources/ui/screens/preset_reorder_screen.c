#include "preset_reorder_screen.h"

#include "play_screen.h"
#include "storage/preset_order.h"
#include "ui/render/ui_kit.h"
#include "ui/ui_geometry.h"
#include "ui/ui_palette.h"

bool gp100_preset_reorder_render(gp100_display_canvas_t *canvas,
                                  const gp100_preset_reorder_t *state,
                                  gp100_preset_name_loader_t load_name)
{
    enum { visible_rows = 5, row_height = 19, list_top = 16 };
    if (canvas == NULL || state == NULL ||
        canvas->width < GP100_UI_LOGICAL_WIDTH ||
        canvas->height < GP100_UI_LOGICAL_HEIGHT ||
        state->cursor >= GP100_USER_PRESETS || state->from >= GP100_USER_PRESETS) {
        return false;
    }

    const gp100_kit_t k = gp100_kit_begin(canvas);
    const uint16_t accent = gp100_kit_ink(&k, GP100_UI_MODE_PICKER_COLOR);
    uint16_t first = state->cursor > visible_rows / 2
        ? (uint16_t)(state->cursor - visible_rows / 2) : 0u;

    if (first > GP100_USER_PRESETS - visible_rows) {
        first = GP100_USER_PRESETS - visible_rows;
    }
    gp100_kit_header(&k, NULL, state->moving ? "Moving" : "Reorder presets", false, NULL, 0u);
    for (uint16_t row = 0u; row < visible_rows; ++row) {
        const uint16_t position = first + row;
        const uint16_t source = state->moving
            ? gp100_preset_order_move_position(position, state->cursor, state->from)
            : position;
        const bool selected = state->cursor == position;
        const bool picked = selected && state->moving;
        const int y = list_top + row * row_height, shift = picked ? 6 : 0;
        const uint16_t color = picked ? k.bg : selected ? k.fg : k.muted;
        uint16_t song, scenes;
        char code[GP100_PRESET_CODE_SIZE];
        char name[GP100_PRESET_NAME_SIZE + 1u] = "Empty";

        if (load_name != NULL) {
            load_name(source, name);
        }
        gp100_play_song(source, &song, &scenes);
        if (!gp100_play_screen_patch_code(position, code)) {
            return false;
        }
        if (selected) {
            gp100_round_box(canvas, 5.0f + (float)shift, (float)y, 150.0f - (float)shift, (float)row_height, 5.0f, 0.0f, picked ? accent : k.panel, 255u);
            if (!picked) gp100_round_box(canvas, 5.0f, (float)y, 150.0f, (float)row_height, 5.0f, 1.3f, accent, 255u);
        }
        (void)gp100_smooth_text(canvas, GP100_KIT_TEXT, 12 + shift, y + 6, code, 34, SMOOTH_LEFT, color);
        (void)gp100_smooth_text(canvas, GP100_KIT_TEXT, (source == song ? 46 : 56) + shift, y + 6, name, source == song ? 102 : 92, SMOOTH_LEFT, color);
    }
    if (state->save_failed) gp100_kit_warning(&k, "Save failed");
    else gp100_kit_hint(&k, state->moving ? "[PARA] drop  [EXIT] cancel" : "[PARA] pick up  [EXIT] back");
    return true;
}
