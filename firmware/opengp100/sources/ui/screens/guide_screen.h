#ifndef GP100_GUIDE_SCREEN_H
#define GP100_GUIDE_SCREEN_H

#include "ui/render/display_text.h"
#include "ui/ui_model.h"

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GP100_GUIDE_PAGE_COUNT 9u
#define GP100_GUIDE_MAX_LINES 6u

size_t gp100_guide_page_for_mode(gp100_ui_mode_t mode, bool picker_open);
const char *gp100_guide_page_title(size_t page);
/* What row `index` of a page says, or NULL past its last row. */
const char *gp100_guide_page_line(size_t page, size_t index);

/* Every text of the page has room beside its buttons. */
bool gp100_guide_page_fits(size_t page);

bool gp100_guide_screen_render(gp100_display_canvas_t *canvas, size_t page);

#ifdef __cplusplus
}
#endif

#endif
