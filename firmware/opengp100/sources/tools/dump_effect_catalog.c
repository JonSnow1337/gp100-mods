/* Host tool: prints every effect family, algorithm and parameter (index, storage slot, name, range) as JSON.
 * The Editor tab uses this (src/gp100mods/data/opengp100_params.json) so its labels come from the firmware itself.
 * Build and run (from sources/, after a host build that made libgp100_core.a):
 *   gcc -I. tools/dump_effect_catalog.c <host-build>/libgp100_core.a -lm -o dump_effect_catalog && ./dump_effect_catalog */
#include "audio/effects/effect_catalog.h"

#include <stdio.h>

static void quote(const char *s)
{
    putchar('"');
    for (; s != NULL && *s != '\0'; ++s) {
        if (*s == '"' || *s == '\\') putchar('\\');
        putchar(*s);
    }
    putchar('"');
}

int main(void)
{
    printf("{\"families\":[");
    for (size_t f = 0; f < GP100_EFFECT_FAMILY_COUNT; ++f) {
        const gp100_effect_family_t family = (gp100_effect_family_t)f;
        printf("%s{\"id\":%zu,\"name\":", f ? "," : "", f);
        quote(gp100_effect_family_name(family));
        printf(",\"algorithms\":[");
        for (size_t a = 0; a < gp100_effect_algorithm_count(family); ++a) {
            uint32_t id = 0;
            (void)gp100_effect_algorithm_id(family, a, &id);
            printf("%s{\"index\":%zu,\"id\":%u,\"name\":", a ? "," : "", a, id);
            quote(gp100_effect_algorithm_name(family, a));
            printf(",\"available\":%s,\"user_slot\":%s,\"params\":[",
                   gp100_effect_available(family, a) ? "true" : "false",
                   gp100_effect_algorithm_is_user_slot(family, a) ? "true" : "false");
            for (size_t p = 0; p < gp100_effect_parameter_count(family, a); ++p) {
                gp100_parameter_rule_t rule;
                uint8_t slot = 0;
                const char *name = gp100_effect_parameter_name(family, a, p);
                if (!gp100_effect_parameter_rule(family, a, p, NULL, &rule) ||
                    !gp100_effect_parameter_storage_slot(family, a, p, &slot)) {
                    continue;
                }
                printf("%s{\"index\":%zu,\"slot\":%u,\"name\":", p ? "," : "", p, slot);
                quote(name);
                printf(",\"min\":%g,\"max\":%g,\"default\":%g}", rule.minimum, rule.maximum, rule.default_value);
            }
            printf("]}");
        }
        printf("]}");
    }
    printf("]}\n");
    return 0;
}
