/* A preset in Valeton's format with a knob that is NaN: does the repair at recall let it through to the effects? */
#include "storage/preset_normalize.h"
#include "audio/effects/effect_catalog.h"
#include "audio/effects/effect_chain.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
    gp100_preset_record_t r; gp100_effect_chain_t chain; static gp100_effect_runtime_t rt; uint32_t actions[9];
    const gp100_effect_catalog_t catalog = gp100_effect_catalog_core();
    memset(&r, 0, sizeof r);
    for (int f = 0; f < 9; ++f) gp100_preset_select_algorithm(&r, f, 0), gp100_preset_set_effect_enabled(&r, f, true);
    (void)gp100_preset_normalize(&r, &catalog);
    const size_t at = 0x44 + 1 * 60;                    /* distortion, first knob */
    memcpy(&r.bytes[at], "\x00\x00\xc0\x7f", 4);        /* NaN */
    gp100_preset_update_crc(&r);
    printf("checksum ok: %d\n", gp100_preset_validate(&r) == GP100_PRESET_VALID);
    printf("repairs: 0x%x\n", (unsigned)gp100_preset_normalize(&r, &catalog));
    const bool ok = gp100_effect_chain_from_preset(&chain, &r) && gp100_effect_runtime_apply_preset(&rt, &r, actions);
    printf("recalled: %d, knob in the running effect: %f\n", ok, rt.slots[1].parameters[0]);
    memcpy(&r.bytes[at], "\x00\x00\x80\x7f", 4);
    printf("with infinity instead, repairs: 0x%x\n", (unsigned)gp100_preset_normalize(&r, &catalog));
}
