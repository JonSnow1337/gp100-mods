#ifndef GP100_PRESET_ORDER_H
#define GP100_PRESET_ORDER_H

#include "flash_update.h"
#include "preset_record.h"

#define GP100_PRESET_ORDER_BYTES (2u * GP100_FLASH_SECTOR_SIZE)

typedef struct gp100_preset_order {
    /* Each displayed position refers to one stable slot in the preset store. */
    uint8_t slots[GP100_PRESETS_PER_BANK];
} gp100_preset_order_t;

/* Find a stable slot's displayed position or return GP100_PRESETS_PER_BANK. */
uint16_t gp100_preset_order_position(const gp100_preset_order_t *order,
                                    uint16_t slot);

/* Both endpoints and position are zero-based. */
uint16_t gp100_preset_order_move_position(uint16_t position, uint16_t from,
                                         uint16_t to);
bool gp100_preset_order_move(gp100_preset_order_t *order, uint16_t from,
                             uint16_t to);

/* An empty or invalid journal loads the original order. */
void gp100_preset_order_load(const uint8_t *region, gp100_preset_order_t *order);
bool gp100_preset_order_save(const uint8_t *region,
                             const gp100_flash_update_hooks_t *hooks,
                             const gp100_preset_order_t *order);

#endif
