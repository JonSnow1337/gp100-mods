#ifndef GP100_LOOP_STORAGE_H
#define GP100_LOOP_STORAGE_H

/* Saves and loads loops (storage/user_store.h) a sector at a time from the main loop, for the Looper's list (ui/screens/loops_screen.h) and for the
 * computer, which also reads, writes and deletes any entry of the storage and fetches the loop that is in the looper.
 *
 * Commands (edit protocol 17). Payloads are nibble coded as in vendor_sysex_og_edit.h, and every reply starts with a gp100_og_edit_status_t;
 * only `data` is packed tighter: seven bytes become eight, the first of which has their top bits (bit 0 = the first byte). Numbers are little endian. */

#include "app/firmware_runtime.h"
#include "protocol/midi/sysex/vendor_sysex.h"
#include "storage/flash_update.h"

#define GP100_STORE_COMMANDS UINT32_C(0x4f470200)
/* read: [OK, layout, sectors u16, free sectors u16, entries, most entries, job (gp100_loop_job_t), percent, last result (gp100_loop_result_t),
 * changes u16]. `changes` is another number when an entry came or went */
#define GP100_STORE_INFO UINT32_C(0x4f470200)
/* read [index]: [OK, index, type, id u32, bytes u32, CRC-32 u32, sectors u16, name 24 bytes, info 32 bytes]; BAD_PARAMETER behind the last one */
#define GP100_STORE_ENTRY UINT32_C(0x4f470201)
/* read [id u32, offset u32]: [OK, offset u32] data: GP100_STORE_PIECE bytes, or what is left */
#define GP100_STORE_READ UINT32_C(0x4f470202)
/* write [type, bytes u32, name 24 bytes, info 32 bytes]: a new entry. FULL: no room. REJECTED: something else runs */
#define GP100_STORE_BEGIN UINT32_C(0x4f470203)
/* write [offset u32] data: in order, without gaps; the last piece may come twice. The answer comes when it is stored */
#define GP100_STORE_DATA UINT32_C(0x4f470204)
/* write [CRC-32 u32]: [OK, id u32]. BAD_PARAMETER: not what was sent; nothing is kept */
#define GP100_STORE_COMMIT UINT32_C(0x4f470205)
/* write [id u32] */
#define GP100_STORE_DELETE UINT32_C(0x4f470206)
/* write: end a job or an unfinished entry */
#define GP100_STORE_CANCEL UINT32_C(0x4f470207)
/* The loop in the looper, packed on the way. It may play meanwhile; recording or an overdub ends it (REJECTED).
 * read: [OK, bytes u32, info 32 bytes]. REJECTED: there is none, or it is being recorded */
#define GP100_LOOP_GET UINT32_C(0x4f470208)
/* read [offset u32]: as STORE_READ, but in order; the last piece can be read again */
#define GP100_LOOP_GET_DATA UINT32_C(0x4f470209)
/* read, behind the last piece: [OK, CRC-32 u32] */
#define GP100_LOOP_GET_END UINT32_C(0x4f47020a)
/* write: store the loop in the looper; INFO shows how far it is. REJECTED also when it is stored already (READ_LOOPER, flag 32) */
#define GP100_LOOP_SAVE UINT32_C(0x4f47020b)
/* write [id u32]: put a stored loop into the looper, in place of the one there */
#define GP100_LOOP_LOAD UINT32_C(0x4f47020c)
#define GP100_STORE_PIECE 224u

typedef struct
{
    bool redraw;
    bool settings;      /* the Looper's Mode was changed by a load */
} gp100_loop_storage_updates_t;

/* hooks: NULL = no flash to write to. */
void GP100_LoopStorageInitialize(gp100_firmware_runtime_t *runtime, const gp100_flash_update_hooks_t *hooks);
bool GP100_LoopStorageAddress(uint32_t address);
/* Main loop, interrupts on. */
void GP100_LoopStorageHandle(const gp100_sysex_view_t *request, uint8_t *response, size_t *responseSize);
/* One step of what runs. */
gp100_loop_storage_updates_t GP100_LoopStorageService(void);
bool GP100_LoopStorageBusy(void);

#endif
