#ifndef GP100_USER_STORE_H
#define GP100_USER_STORE_H

/* General storage for what the player saves: loops now, other types later. It lies in the flash before the cabinets. Updates and factory resets
 * leave it alone: every update file, ours and Valeton's V2.1, writes up to 0x31faec (update_file.SEC0_SIZE in the app; ours is filled up with
 * 0xff to the same size), so it begins behind that and not right behind the boot animation (tests/test_loops.py checks it).
 *
 * An entry is one head sector and data sectors anywhere in the area, so deleting leaves no gaps that are too small. Head sector, little endian:
 *     0  "OGST"   4  layout (1)   5  type   6  data sectors u16   8  data bytes u32   12  CRC-32 of the data
 *    16  CRC-32 of the sector list   20  id u32, counts up   24  name, 24 bytes, NUL padded   48  info, 32 bytes, its meaning depends on the type
 *    80  0xff   252  CRC-32 of bytes 0 to 251   256  sector list: u16 each, counted from the start of the area
 * The first page is written last: an entry that was cut off is not there, and its sectors are free. An entry of a type this firmware does not
 * know keeps its place. The layout must stay as it is for that; what is new goes into `info` and the data. */

#include "flash_update.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GP100_USER_STORE_BASE UINT32_C(0x00320000)
#define GP100_USER_STORE_END UINT32_C(0x00680000)
#define GP100_USER_STORE_SECTORS ((GP100_USER_STORE_END - GP100_USER_STORE_BASE) / GP100_FLASH_SECTOR_SIZE)
#define GP100_USER_STORE_LAYOUT 1u
#define GP100_USER_STORE_ENTRIES 64u
#define GP100_USER_STORE_NAME_BYTES 24u
#define GP100_USER_STORE_INFO_BYTES 32u
#define GP100_USER_STORE_TYPE_LOOP 1u       /* looper/loop_codec.h */

typedef struct gp100_user_entry {
    uint32_t id;
    uint32_t length;
    uint32_t crc;
    uint16_t sectors;       /* of data; the head is one more */
    uint16_t head;
    uint8_t type;
    char name[GP100_USER_STORE_NAME_BYTES];         /* always ends with a NUL */
    uint8_t info[GP100_USER_STORE_INFO_BYTES];
} gp100_user_entry_t;

typedef struct gp100_user_store {
    const uint8_t *flash;                           /* the area, mapped */
    const gp100_flash_update_hooks_t *hooks;
    uint16_t heads[GP100_USER_STORE_ENTRIES];       /* oldest first */
    uint8_t count;
    uint32_t next_id;
    uint16_t free_sectors;
    uint16_t changes;                               /* counts up when an entry comes or goes */
    uint8_t used[(GP100_USER_STORE_SECTORS + 7u) / 8u];
    /* The entry being written. */
    bool writing;
    gp100_user_entry_t next;
    uint32_t written;
    uint32_t crc;
    uint16_t list[GP100_USER_STORE_SECTORS];
    uint8_t sector[GP100_FLASH_SECTOR_SIZE];
} gp100_user_store_t;

/* Reads what is there. */
void gp100_user_store_init(gp100_user_store_t *store, const uint8_t *flash, const gp100_flash_update_hooks_t *hooks);
bool gp100_user_store_entry(const gp100_user_store_t *store, size_t index, gp100_user_entry_t *entry);
bool gp100_user_store_find(const gp100_user_store_t *store, uint32_t id, gp100_user_entry_t *entry);
/* False if the piece is not all inside the entry. Does not check the CRC. */
bool gp100_user_store_read(const gp100_user_store_t *store, const gp100_user_entry_t *entry, uint32_t offset, uint8_t *data, size_t size);
bool gp100_user_store_fits(const gp100_user_store_t *store, uint32_t length);

/* Write: begin, exactly `length` bytes in any pieces, finish. Every 4096 bytes write a sector (some 50 ms, interrupts off). After a false the
 * write is over and nothing of it is there. */
bool gp100_user_store_begin(gp100_user_store_t *store, uint8_t type, const char *name, const uint8_t info[GP100_USER_STORE_INFO_BYTES],
                            uint32_t length);
bool gp100_user_store_write(gp100_user_store_t *store, const uint8_t *data, size_t size);
bool gp100_user_store_finish(gp100_user_store_t *store, uint32_t *id);
void gp100_user_store_cancel(gp100_user_store_t *store);
bool gp100_user_store_delete(gp100_user_store_t *store, uint32_t id);

/* CRC-32 in pieces: start with 0. */
uint32_t gp100_user_store_crc(uint32_t crc, const uint8_t *data, size_t size);

#ifdef __cplusplus
}
#endif

#endif
