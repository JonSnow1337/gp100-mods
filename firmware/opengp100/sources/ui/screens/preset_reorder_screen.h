#ifndef GP100_PRESET_REORDER_SCREEN_H
#define GP100_PRESET_REORDER_SCREEN_H

#include "storage/preset_record.h"
#include "ui/render/display_text.h"

typedef struct gp100_preset_reorder {
    uint16_t cursor;
    uint16_t from;
    bool moving;
    bool save_failed;
} gp100_preset_reorder_t;

typedef void (*gp100_preset_name_loader_t)(uint16_t position,
    char name[GP100_PRESET_NAME_SIZE + 1u]);

bool gp100_preset_reorder_render(gp100_display_canvas_t *canvas,
                                  const gp100_preset_reorder_t *state,
                                  gp100_preset_name_loader_t load_name,
                                  const gp100_bitmap_font_t *font);

#endif
