#ifndef GP100_SECTOR_JOURNAL_H
#define GP100_SECTOR_JOURNAL_H

/* User cabinets and User AMP descriptors share flash sectors (Valeton's layout), and a change erases the whole sector. So that a power cut
 * does not take the neighbours with it, gp100_flash_update first stores what the sector will hold in two spare sectors right behind the
 * cabinets; the next start finishes what was cut off. Nothing else writes there; a full reset erases them with the cabinets.
 *
 * First sector: the 4096 bytes. Second sector: 16 pages, used one after the other, little endian:
 *     0  "OGJ1"   4  flash offset of the sector   8  CRC-32 of the 4096 bytes   12  CRC-32 of bytes 0 to 11
 *    16  0xffffffff until the sector is written, then 0 */

#include "flash_update.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GP100_SECTOR_JOURNAL_BASE UINT32_C(0x006f5000)
#define GP100_SECTOR_JOURNAL_BYTES (2u * GP100_FLASH_SECTOR_SIZE)

/* `data`: a whole sector, as it will be at `target`. After true the sector may be erased; `*page` is for gp100_sector_journal_done. */
bool gp100_sector_journal_keep(const gp100_flash_update_hooks_t *hooks, uint32_t target, const uint8_t *data, uint32_t *page);
/* False if the copy could not be closed: then the next start would write it again, over anything newer. */
bool gp100_sector_journal_done(const gp100_flash_update_hooks_t *hooks, uint32_t page);
/* At the start, before anything is read or written there. `workspace`: a sector. True if it finished a write that was cut off. */
bool gp100_sector_journal_recover(const gp100_flash_update_hooks_t *hooks, uint8_t *workspace);

#ifdef __cplusplus
}
#endif

#endif
