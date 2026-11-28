/* Host tool: draws the pedal's own effect pictures (ui/render/effect_art.c) for every family and algorithm and writes them as
 * binary PPM files  <outdir>/f<family>_<algorithm>.ppm  (27x25, plus f<family>_unknown.ppm). The Editor tab shows these
 * (src/gp100mods/data/effect_art/*.png, made from the PPMs by tools/effect_art_to_png.py), so the app looks like the pedal.
 * Build and run (from sources/, after a host build that made libgp100_core.a):
 *   gcc -I. tools/dump_effect_art.c <host-build>/libgp100_core.a -lm -o dump_effect_art && ./dump_effect_art <outdir> */
#include "audio/effects/effect_catalog.h"
#include "storage/patch_chain.h"
#include "ui/render/effect_art.h"
#include "ui/ui_palette.h"

#include <stdio.h>

static void write_ppm(const char *dir, const char *name, const uint16_t *px)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n%u %u\n255\n", GP100_EFFECT_ART_WIDTH, GP100_EFFECT_ART_HEIGHT);
    for (unsigned i = 0; i < GP100_EFFECT_ART_WIDTH * GP100_EFFECT_ART_HEIGHT; ++i) {
        const uint16_t v = px[i];
        const unsigned r = (v >> 11) & 31u, g = (v >> 5) & 63u, b = v & 31u;
        fputc((int)(r << 3 | r >> 2), f); fputc((int)(g << 2 | g >> 4), f); fputc((int)(b << 3 | b >> 2), f);
    }
    fclose(f);
}

static void draw(const char *dir, const char *name, size_t family, uint16_t model, uint16_t accent)
{
    uint16_t px[GP100_EFFECT_ART_WIDTH * GP100_EFFECT_ART_HEIGHT];
    gp100_display_canvas_t canvas;
    for (size_t i = 0; i < sizeof(px) / sizeof(px[0]); ++i) px[i] = GP100_UI_BACKGROUND;
    gp100_display_canvas_init(&canvas, px, GP100_EFFECT_ART_WIDTH, GP100_EFFECT_ART_HEIGHT, GP100_EFFECT_ART_WIDTH);
    gp100_effect_art_draw(&canvas, 0, 0, GP100_EFFECT_ART_WIDTH, GP100_EFFECT_ART_HEIGHT,
                          (gp100_effect_family_t)family, model, accent, GP100_UI_BACKGROUND, true);
    write_ppm(dir, name, px);
}

int main(int argc, char **argv)
{
    const uint16_t colors[] = GP100_UI_EFFECT_COLORS;
    char name[64];
    if (argc != 2) { fprintf(stderr, "usage: %s <outdir>\n", argv[0]); return 2; }
    for (size_t f = 0; f < GP100_EFFECT_FAMILY_COUNT; ++f) {
        for (size_t a = 0; a < gp100_effect_algorithm_count((gp100_effect_family_t)f); ++a) {
            snprintf(name, sizeof(name), "f%zu_%zu", f, a);
            draw(argv[1], name, f, (uint16_t)a, colors[f]);
        }
        snprintf(name, sizeof(name), "f%zu_unknown", f);
        draw(argv[1], name, f, GP100_PATCH_UNKNOWN_ALGORITHM, colors[f]);
    }
    return 0;
}
