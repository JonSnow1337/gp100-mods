#ifndef GP100_PRESET_ORDER_H
#define GP100_PRESET_ORDER_H

#include "flash_update.h"
#include "preset_record.h"

#define GP100_PRESET_ORDER_BYTES (2u * GP100_FLASH_SECTOR_SIZE)
#define GP100_SONG_SCENES 3u        /* the preset itself and two more */
#define GP100_NO_SCENE 0xffu

typedef struct gp100_preset_order {
    /* Each displayed position refers to one stable slot in the preset store. */
    uint8_t slots[GP100_USER_PRESETS];
    /* Scenes (issue #60): each preset can have shortcuts to two others, which the footswitches go through with it: 1 + their slots, 0 = none.
     * By slot, so they lead to the same presets wherever those are displayed. A preset can be a scene of several others. */
    uint8_t scenes[GP100_USER_PRESETS][GP100_SONG_SCENES - 1u];
} gp100_preset_order_t;

/* The song to play around the preset at `position`, as positions, the preset with the shortcuts first: that of the preset at `home` if
 * `position` is in it, else its own, else the first one it is a scene of. Returns how many presets, 1 = no scenes. */
uint16_t gp100_preset_order_song(const gp100_preset_order_t *order, uint16_t position, uint16_t home, uint8_t positions[GP100_SONG_SCENES]);

/* The first of these presets gets the others as its scenes; alone it has none afterwards. GP100_NO_SCENE = no more.
 * False = a position that does not exist, or one twice. */
bool gp100_preset_order_song_valid(const uint8_t positions[GP100_SONG_SCENES]);
bool gp100_preset_order_set_song(gp100_preset_order_t *order, const uint8_t positions[GP100_SONG_SCENES]);

/* For the computer: the songs with scenes, three positions each, without the first `skip`. Returns how many there are in all. */
uint16_t gp100_preset_order_songs(const gp100_preset_order_t *order, uint16_t skip, uint8_t (*songs)[GP100_SONG_SCENES], uint16_t room);

/* Find a stable slot's displayed position or return GP100_USER_PRESETS. */
uint16_t gp100_preset_order_position(const gp100_preset_order_t *order,
                                    uint16_t slot);

/* Both endpoints and position are zero-based. */
uint16_t gp100_preset_order_move_position(uint16_t position, uint16_t from,
                                         uint16_t to);
bool gp100_preset_order_move(gp100_preset_order_t *order, uint16_t from,
                             uint16_t to);

/* An empty or invalid journal loads the original order. The order of an older version holds 99 slots; the others follow it, and as
 * long as they do, that format is written, so that the older version still finds it. With scenes another format holds the scenes too. */
void gp100_preset_order_load(const uint8_t *region, gp100_preset_order_t *order);
bool gp100_preset_order_save(const uint8_t *region,
                             const gp100_flash_update_hooks_t *hooks,
                             const gp100_preset_order_t *order);

#endif
