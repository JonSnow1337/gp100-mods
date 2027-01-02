#ifndef GP100_BOOT_LOGO_H
#define GP100_BOOT_LOGO_H

#include "ui/render/display_canvas.h"
#include "ui/render/display_framebuffer.h"

/* What the screen shows at the start, until it is over: the boot animation the app has installed (ui/boot_animation.h), else the
 * built-in logo. */
void GP100_BootLogoShow(gp100_display_canvas_t *canvas,
                        gp100_display_framebuffer_t *framebuffer,
                        const gp100_display_hooks_t *hooks);

#endif
