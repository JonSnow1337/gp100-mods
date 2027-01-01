#ifndef GP100_PRESET_ORDER_H
#define GP100_PRESET_ORDER_H

#include "flash_update.h"
#include "preset_record.h"

#define GP100_PRESET_ORDER_BYTES (2u * GP100_FLASH_SECTOR_SIZE)
#define GP100_SONG_SCENES 3u        /* the preset itself and two more */
#define GP100_SCENE_MARK_BYTES ((GP100_USER_PRESETS + 7u) / 8u)

typedef struct gp100_preset_order {
    /* Each displayed position refers to one stable slot in the preset store. */
    uint8_t slots[GP100_USER_PRESETS];
    /* Scenes (issue #60): bit n = the preset in slot n is a scene of the one displayed above it. By slot, so a mark goes with its preset. */
    uint8_t scenes[GP100_SCENE_MARK_BYTES];
} gp100_preset_order_t;

/* The song that the preset at `position` belongs to: its first position and how many presets it has, 1 = no scenes. A mark that can not
 * count (on the first preset, or after GP100_SONG_SCENES) starts a song of its own. */
void gp100_preset_order_song(const gp100_preset_order_t *order, uint16_t position, uint16_t *first, uint16_t *count);

/* The marks by displayed position, for the computer; those that can not count are left out. */
void gp100_preset_order_scene_marks(const gp100_preset_order_t *order, uint8_t marks[GP100_SCENE_MARK_BYTES]);
void gp100_preset_order_set_scene_marks(gp100_preset_order_t *order, const uint8_t marks[GP100_SCENE_MARK_BYTES]);

/* A move by hand (Global > Presets). A song takes its scenes along, inside a song its presets change places, a scene that leaves its song
 * is a preset of its own, and nothing lands between the scenes of another song. Tells where the preset is now. */
bool gp100_preset_order_move_song(gp100_preset_order_t *order, uint16_t from, uint16_t to, uint16_t *landed);

/* Find a stable slot's displayed position or return GP100_USER_PRESETS. */
uint16_t gp100_preset_order_position(const gp100_preset_order_t *order,
                                    uint16_t slot);

/* Both endpoints and position are zero-based. */
uint16_t gp100_preset_order_move_position(uint16_t position, uint16_t from,
                                         uint16_t to);
bool gp100_preset_order_move(gp100_preset_order_t *order, uint16_t from,
                             uint16_t to);

/* An empty or invalid journal loads the original order. The order of an older version holds 99 slots; the others follow it, and as
 * long as they do, that format is written, so that the older version still finds it. With scenes a third format holds the marks too. */
void gp100_preset_order_load(const uint8_t *region, gp100_preset_order_t *order);
bool gp100_preset_order_save(const uint8_t *region,
                             const gp100_flash_update_hooks_t *hooks,
                             const gp100_preset_order_t *order);

#endif
