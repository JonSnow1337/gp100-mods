#ifndef GP100_CAPTURE_STORE_H
#define GP100_CAPTURE_STORE_H

/* Flash slots for the user's NAM captures (a2f_blob.h files). The area sits between the user-amp bank (ends 0x6cb000)
 * and the user cabinets (start 0x6e0000), unused by the stock firmware, and is not touched by a factory reset. */

#include <stdint.h>

#define GP100_CAPTURE_STORE_BASE UINT32_C(0x006cb000)
#define GP100_CAPTURE_SLOT_COUNT 10u
#define GP100_CAPTURE_SLOT_BYTES 0x2000u   /* two flash sectors; an A2-Lite capture is 7.4 KB */
#define GP100_CAPTURE_STORE_END (GP100_CAPTURE_STORE_BASE + GP100_CAPTURE_SLOT_COUNT * GP100_CAPTURE_SLOT_BYTES)

#define GP100_CAPTURE_SLOT_ADDRESS(slot) (GP100_CAPTURE_STORE_BASE + (uint32_t)(slot) * GP100_CAPTURE_SLOT_BYTES)

#endif
