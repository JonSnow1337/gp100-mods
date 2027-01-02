#include "boot_logo.h"

#include "assets/ui/iq_boot_logo.h"
#include "board/board.h"
#include "ui/boot_animation.h"

#include "fsl_common.h"

#include <string.h>

#define GP100_BOOT_LOGO_FADE_STEPS 32u
#define GP100_BOOT_LOGO_FRAME_MS 40u
#define GP100_BOOT_LOGO_HOLD_MS 2000u
#define GP100_BOOT_LOGO_BLACK_MS 80u
#define GP100_BOOT_LOGO_BACKGROUND_BGR888 UINT32_C(0x00f5f1ec)
#define GP100_IQ_LOGO_INK_BGR888 UINT32_C(0x006e5a3a)
/* A last frame that did not reach the panel is sent once more after this long. */
#define GP100_BOOT_LOGO_RETRY_MS 20u

_Static_assert(GP100_IQ_LOGO_WIDTH <= GP100_DISPLAY_HEIGHT &&
    GP100_IQ_LOGO_HEIGHT <= GP100_DISPLAY_WIDTH, "IQ logo fits landscape");

/* What GP100_BootLogoShow was given. */
static gp100_display_canvas_t *s_canvas;
static gp100_display_framebuffer_t *s_framebuffer;
static const gp100_display_hooks_t *s_displayHooks;

static void GP100_WaitForBootLogoTime(uint32_t startedAt, uint32_t elapsedMs)
{
    while ((uint32_t)(g_gp100_board_state.milliseconds - startedAt) < elapsedMs)
    {
        __WFI();
    }
}

static uint16_t GP100_BootLogoColor(uint32_t inkWeight, uint32_t brightness)
{
    const uint32_t fullWeight = GP100_BOOT_LOGO_FADE_STEPS * 15u;
    uint32_t color = 0u;

    for (uint32_t shift = 0u; shift < 24u; shift += 8u)
    {
        const uint32_t background = (GP100_BOOT_LOGO_BACKGROUND_BGR888 >> shift) & 0xffu;
        const uint32_t ink = (GP100_IQ_LOGO_INK_BGR888 >> shift) & 0xffu;
        const uint32_t component =
            (background * (fullWeight - inkWeight) + ink * inkWeight +
             fullWeight / 2u) / fullWeight;
        const uint32_t scaled =
            (component * brightness + GP100_BOOT_LOGO_FADE_STEPS / 2u) /
            GP100_BOOT_LOGO_FADE_STEPS;
        color |= scaled << shift;
    }
    return gp100_display_bgr888_to_rgb565(color);
}

static bool GP100_FadeBootLogo(bool fadeOut)
{
    const int32_t x = (s_canvas->width - GP100_IQ_LOGO_WIDTH) / 2u;
    const int32_t y = (s_canvas->height - GP100_IQ_LOGO_HEIGHT) / 2u;
    uint16_t palette[16];
    gp100_display_flush_result_t result;
    uint32_t step = 0u;

    const uint32_t startedAt = g_gp100_board_state.milliseconds;
    for (;;)
    {
        GP100_WaitForBootLogoTime(startedAt, step * GP100_BOOT_LOGO_FRAME_MS);
        /* Use elapsed time so a slow panel transfer skips stale fade steps. */
        const uint32_t elapsed = g_gp100_board_state.milliseconds - startedAt;
        step = elapsed / GP100_BOOT_LOGO_FRAME_MS;
        if (step > GP100_BOOT_LOGO_FADE_STEPS)
        {
            step = GP100_BOOT_LOGO_FADE_STEPS;
        }
        const uint32_t inkStep = fadeOut ? GP100_BOOT_LOGO_FADE_STEPS : step;
        const uint32_t brightness = fadeOut ? GP100_BOOT_LOGO_FADE_STEPS - step
                                           : GP100_BOOT_LOGO_FADE_STEPS;
        for (uint32_t index = 0u; index < 16u; ++index)
        {
            palette[index] = GP100_BootLogoColor(inkStep * index, brightness);
        }
        if (!gp100_display_fill_rect(
                s_canvas, 0, 0, s_canvas->width, s_canvas->height, palette[0]) ||
            !gp100_display_blit_indexed(
                s_canvas, x, y, GP100_IQ_LOGO_WIDTH, GP100_IQ_LOGO_HEIGHT,
                gp100_iq_logo_coverage, GP100_IQ_LOGO_WIDTH / 2u, 0u, 4u, palette, 16u, false))
        {
            return false;
        }
        /* Each newer fade frame can retry an interrupted panel upload. */
        result = gp100_display_flush(s_framebuffer, s_displayHooks);
        if (step == GP100_BOOT_LOGO_FADE_STEPS)
        {
            break;
        }
        ++step;
    }
    if (result == GP100_DISPLAY_FLUSH_TRANSFER_FAILED)
    {
        GP100_WaitForBootLogoTime(g_gp100_board_state.milliseconds,
                                 GP100_BOOT_LOGO_RETRY_MS);
        result = gp100_display_flush(s_framebuffer, s_displayHooks);
    }
    return result >= GP100_DISPLAY_UNCHANGED;
}

/* Boot animation stored by the gp100-mods app in a reserved flash area (see ui/boot_animation.h). Returns false when
 * no valid animation is installed, so the built-in logo is shown instead. */
_Static_assert(GP100_DISPLAY_WIDTH * GP100_DISPLAY_HEIGHT == 128u * 160u, "boot animation scratch size");
static uint8_t s_bootAnimScratch[GP100_DISPLAY_WIDTH * GP100_DISPLAY_HEIGHT]
    __attribute__((section(".sdram_noinit"), aligned(4)));

static bool GP100_PlayBootAnimation(void)
{
    const uint8_t *const area =
        (const uint8_t *)(uintptr_t)(0x60000000u + GP100_BOOT_ANIM_FLASH_OFFSET);
    gp100_boot_anim_t anim;
    uint16_t palette[256];
    uint16_t lastFrame = 0xffffu;
    uint32_t startedAt;

    if (!gp100_boot_anim_parse(area, GP100_BOOT_ANIM_AREA_BYTES, (uint16_t)s_canvas->width,
                               (uint16_t)s_canvas->height, &anim))
    {
        return false;
    }
    memset(palette, 0, sizeof(palette));
    memcpy(palette, anim.palette, (size_t)anim.palette_count * sizeof(uint16_t));
    startedAt = g_gp100_board_state.milliseconds;
    for (;;)
    {
        const uint16_t frame = gp100_boot_anim_frame_at(
            &anim, g_gp100_board_state.milliseconds - startedAt);
        const uint8_t *pixels = NULL;

        if (frame >= anim.frame_count)
        {
            break;
        }
        if (frame == lastFrame)
        {
            __WFI();
            continue;
        }
        if (!gp100_boot_anim_frame_pixels(&anim, frame, s_bootAnimScratch, &pixels) ||
            !gp100_display_blit_indexed(s_canvas, 0, 0, anim.width, anim.height, pixels,
                                        anim.width, 0u, 8u, palette, 256u, false))
        {
            return lastFrame != 0xffffu;
        }
        (void)gp100_display_flush(s_framebuffer, s_displayHooks);
        lastFrame = frame;
    }
    return true;
}

void GP100_BootLogoShow(gp100_display_canvas_t *canvas,
                        gp100_display_framebuffer_t *framebuffer,
                        const gp100_display_hooks_t *hooks)
{
    s_canvas = canvas;
    s_framebuffer = framebuffer;
    s_displayHooks = hooks;
    if (GP100_PlayBootAnimation())
    {
        return;
    }
    if (!GP100_FadeBootLogo(false))
    {
        return;
    }
    GP100_WaitForBootLogoTime(g_gp100_board_state.milliseconds, GP100_BOOT_LOGO_HOLD_MS);
    if (GP100_FadeBootLogo(true))
    {
        GP100_WaitForBootLogoTime(g_gp100_board_state.milliseconds, GP100_BOOT_LOGO_BLACK_MS);
    }
}
