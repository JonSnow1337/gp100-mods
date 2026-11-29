/* Host tool: prints every effect family, algorithm and parameter (index, storage slot, name, range) as JSON. Parameters that
 * are a switch or a list on the pedal also get "choices" (the pedal's own texts, one per value from min to max), and
 * parameters that turn into note values when a Sync switch is on get "sync": {that switch's slot, the note values}.
 * The Editor tab uses this (src/gp100mods/data/opengp100_params.json) so its labels come from the firmware itself.
 * Build and run (from sources/, after a host build that made libgp100_core.a):
 *   gcc -I. tools/dump_effect_catalog.c <host-build>/libgp100_core.a -lm -o dump_effect_catalog && ./dump_effect_catalog */
#include "audio/effects/effect_catalog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void quote(const char *s)
{
    putchar('"');
    for (; s != NULL && *s != '\0'; ++s) {
        if (*s == '"' || *s == '\\') putchar('\\');
        putchar(*s);
    }
    putchar('"');
}

#define MAX_LIST_SPAN 5.0f   /* wider whole-number ranges are knobs even when the pedal adds a unit to them */

static void choices(gp100_effect_family_t family, size_t a, size_t p, const gp100_parameter_rule_t *rule,
                    const float *stored)
{
    printf("\"choices\":[");
    for (long v = (long)rule->minimum; v <= (long)rule->maximum; ++v) {
        char text[32];
        if (gp100_effect_format_parameter_value(family, a, p, (float)v, stored, text, sizeof(text)) < 0) exit(1);
        if (v != (long)rule->minimum) putchar(',');
        quote(text);
    }
    putchar(']');
}

/* A list on the pedal: a few whole numbers that it shows as words rather than as the numbers themselves. */
static bool is_list(gp100_effect_family_t family, size_t a, size_t p, const gp100_parameter_rule_t *rule)
{
    char text[32], number[32];
    if (rule->minimum != (float)(long)rule->minimum || rule->maximum != (float)(long)rule->maximum ||
        rule->maximum - rule->minimum > MAX_LIST_SPAN) return false;
    if (gp100_effect_format_parameter_value(family, a, p, rule->maximum, NULL, text, sizeof(text)) < 0) exit(1);
    snprintf(number, sizeof(number), "%ld", (long)rule->maximum);
    return strcmp(text, number) != 0;
}

static void tempo_sync(gp100_effect_family_t family, size_t a, size_t p, const gp100_parameter_rule_t *base)
{
    const uint16_t slots = gp100_effect_tempo_sync_selector_slots(family, a);
    for (unsigned slot = 0; slot < GP100_PARAMETERS_PER_FAMILY; ++slot) {
        float stored[GP100_PARAMETERS_PER_FAMILY] = {0};
        gp100_parameter_rule_t synced;
        if ((slots & (1u << slot)) == 0u) continue;
        stored[slot] = 1.0f;
        if (!gp100_effect_parameter_rule(family, a, p, stored, &synced) ||
            (synced.minimum == base->minimum && synced.maximum == base->maximum)) continue;
        printf(",\"sync\":{\"slot\":%u,\"default\":%g,", slot, synced.default_value);
        choices(family, a, p, &synced, stored);
        putchar('}');
    }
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
                printf(",\"min\":%g,\"max\":%g,\"default\":%g", rule.minimum, rule.maximum, rule.default_value);
                if (is_list(family, a, p, &rule)) {
                    putchar(',');
                    choices(family, a, p, &rule, NULL);
                }
                tempo_sync(family, a, p, &rule);
                putchar('}');
            }
            printf("]}");
        }
        printf("]}");
    }
    printf("]}\n");
    return 0;
}
