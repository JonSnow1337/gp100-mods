#include "preset_order.h"

#include "flash_commit.h"

#include <string.h>

#define PRESET_ORDER_TAG UINT32_C(0x3152474f) /* OGR1 */

_Static_assert(sizeof(gp100_preset_order_t) <= GP100_FLASH_PAGE_SIZE,
               "The preset order must fit in one flash page");

uint16_t gp100_preset_order_position(const gp100_preset_order_t *order,
                                    uint16_t slot)
{
    for (uint16_t position = 0u; position < GP100_PRESETS_PER_BANK; ++position) {
        if (order->slots[position] == slot) {
            return position;
        }
    }
    return GP100_PRESETS_PER_BANK;
}

uint16_t gp100_preset_order_move_position(uint16_t position, uint16_t from,
                                         uint16_t to)
{
    if (position == from) {
        return to;
    }
    if (from < position && position <= to) {
        return (uint16_t)(position - 1u);
    }
    if (to <= position && position < from) {
        return (uint16_t)(position + 1u);
    }
    return position;
}

bool gp100_preset_order_move(gp100_preset_order_t *order, uint16_t from,
                             uint16_t to)
{
    if (order == NULL || from >= GP100_PRESETS_PER_BANK ||
        to >= GP100_PRESETS_PER_BANK) {
        return false;
    }
    const gp100_preset_order_t before = *order;
    for (uint16_t position = 0u; position < GP100_PRESETS_PER_BANK; ++position) {
        order->slots[gp100_preset_order_move_position(position, from, to)] =
            before.slots[position];
    }
    return true;
}

static bool valid_order(const uint8_t *slots)
{
    bool seen[GP100_PRESETS_PER_BANK] = {false};
    for (size_t i = 0u; i < GP100_PRESETS_PER_BANK; ++i) {
        const uint8_t slot = slots[i];
        if (slot >= GP100_PRESETS_PER_BANK || seen[slot]) {
            return false;
        }
        seen[slot] = true;
    }
    return true;
}

static const uint8_t *latest_order(const uint8_t *region, uint32_t *generation)
{
    const uint8_t *latest = NULL;
    for (size_t offset = 0u; offset < GP100_PRESET_ORDER_BYTES;
         offset += GP100_FLASH_SECTOR_SIZE) {
        const uint8_t *candidate = region + offset;
        uint32_t sequence;
        if (gp100_flash_commit_read(candidate, GP100_PRESETS_PER_BANK,
                                    PRESET_ORDER_TAG, &sequence) &&
            valid_order(candidate) &&
            (latest == NULL || gp100_flash_generation_newer(sequence, *generation))) {
            latest = candidate;
            *generation = sequence;
        }
    }
    return latest;
}

void gp100_preset_order_load(const uint8_t *region, gp100_preset_order_t *order)
{
    uint32_t generation;
    const uint8_t *latest = region == NULL ? NULL : latest_order(region, &generation);
    if (latest != NULL) {
        memcpy(order->slots, latest, sizeof(order->slots));
        return;
    }
    for (size_t i = 0u; i < GP100_PRESETS_PER_BANK; ++i) {
        order->slots[i] = (uint8_t)i;
    }
}

bool gp100_preset_order_save(const uint8_t *region,
                             const gp100_flash_update_hooks_t *hooks,
                             const gp100_preset_order_t *order)
{
    if (region == NULL || hooks == NULL || hooks->read == NULL ||
        hooks->erase_sector == NULL || hooks->program_page == NULL ||
        order == NULL || !valid_order(order->slots)) {
        return false;
    }
    uint32_t generation = 0u;
    const uint8_t *latest = latest_order(region, &generation);
    if (latest != NULL && memcmp(latest, order->slots, sizeof(order->slots)) == 0) {
        return true;
    }
    const uint32_t offset = latest == region ? GP100_FLASH_SECTOR_SIZE : 0u;
    const uint32_t address = GP100_PRESET_ORDER_BASE + offset;
    if (!gp100_flash_bytes_are_erased(region + offset, GP100_FLASH_SECTOR_SIZE) &&
        !hooks->erase_sector(hooks->context, address)) {
        return false;
    }
    return gp100_flash_commit_write(hooks, address, order->slots,
                                    sizeof(order->slots), PRESET_ORDER_TAG,
                                    generation + 1u);
}
