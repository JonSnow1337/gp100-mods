#ifndef GP100_VENDOR_SYSEX_OG_EDIT_H
#define GP100_VENDOR_SYSEX_OG_EDIT_H

/* OpenGP100 live-edit protocol (version 1). Our own commands for native
 * ("OG") patches; the Valeton domains stay as they are. Binary payloads are
 * nibble coded like the rest of the protocol. Every request gets a reply
 * whose first raw byte is a status code (gp100_og_edit_status_t). */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "storage/preset_record.h"
#include "vendor_sysex.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GP100_OG_EDIT_PROTOCOL_VERSION 5u
#define GP100_OG_EDIT_BASE UINT32_C(0x4f470000)
#define GP100_OG_EDIT_HELLO UINT32_C(0x4f470000)        /* read */
#define GP100_OG_EDIT_STATUS UINT32_C(0x4f470001)       /* read */
#define GP100_OG_EDIT_READ_PATCH UINT32_C(0x4f470010)   /* read, raw [chunk] */
#define GP100_OG_EDIT_READ_NAMES UINT32_C(0x4f470012)   /* read, raw [start, count] */
#define GP100_OG_EDIT_SET_PARAM UINT32_C(0x4f470020)    /* write, raw [block id, index, f32 le] */
#define GP100_OG_EDIT_SET_ENABLED UINT32_C(0x4f470021)  /* write, raw [block id, on] */
/* write, raw [block id, switches]: 0 none, bit 0 footswitch -, bit 1 footswitch +, or GP100_PATCH_FOOTSWITCH_EXP (4)
 * for the expression pedal's toe switch, allowed only for the block the expression pedal is linked to */
#define GP100_OG_EDIT_SET_FOOTSWITCH UINT32_C(0x4f470022)
#define GP100_OG_EDIT_REPLACE_BLOCK UINT32_C(0x4f470030) /* write, raw [position, family, algorithm u16 le] */
#define GP100_OG_EDIT_INSERT_BLOCK UINT32_C(0x4f470031) /* write, raw [position, family, algorithm u16 le] */
#define GP100_OG_EDIT_REMOVE_BLOCK UINT32_C(0x4f470032) /* write, raw [position] */
#define GP100_OG_EDIT_MOVE_BLOCK UINT32_C(0x4f470033)   /* write, raw [from, to] */
#define GP100_OG_EDIT_NEW_PATCH UINT32_C(0x4f470034)    /* write, no payload: empty native chain (name/levels kept) */
#define GP100_OG_EDIT_SET_EXPRESSION UINT32_C(0x4f470040) /* write, raw [block id, parameter, heel f32, toe f32] or [0xff] = clear */
#define GP100_OG_EDIT_SET_FIELDS UINT32_C(0x4f470041)   /* write, raw [name 12 bytes NUL padded, level u16 le, tempo u16 le] */
#define GP100_OG_EDIT_SAVE UINT32_C(0x4f470060)         /* write, no payload: save current preset in place */
/* write, raw [slot, name 12 bytes NUL padded]: store a COPY of the edit buffer under that name in another slot; the edit
 * buffer, its name and its unsaved mark are left as they are (protocol 5) */
#define GP100_OG_EDIT_SAVE_AS UINT32_C(0x4f470061)
#define GP100_OG_EDIT_RECALL UINT32_C(0x4f470062)       /* write, raw [position]: load stored preset (also "discard") */

#define GP100_OG_EDIT_CHUNK_BYTES 96u
#define GP100_OG_EDIT_CHUNK_COUNT \
    ((GP100_PRESET_RECORD_SIZE + GP100_OG_EDIT_CHUNK_BYTES - 1u) / GP100_OG_EDIT_CHUNK_BYTES)
#define GP100_OG_EDIT_NAMES_MAX 8u
#define GP100_OG_EDIT_NAME_BYTES GP100_PRESET_NAME_SIZE

typedef enum gp100_og_edit_status {
    GP100_OG_EDIT_OK = 0,
    GP100_OG_EDIT_BAD_REQUEST = 1,
    GP100_OG_EDIT_NOT_NATIVE = 2,
    GP100_OG_EDIT_BAD_BLOCK = 3,
    GP100_OG_EDIT_BAD_PARAMETER = 4,
    GP100_OG_EDIT_CPU_LIMIT = 5,
    GP100_OG_EDIT_MEMORY_LIMIT = 6,
    GP100_OG_EDIT_FULL = 7,
    GP100_OG_EDIT_REJECTED = 8
} gp100_og_edit_status_t;

typedef enum gp100_og_edit_result {
    GP100_OG_EDIT_UNHANDLED = 0,
    GP100_OG_EDIT_RESPONSE = 2
} gp100_og_edit_result_t;

typedef struct gp100_og_edit_effect {
    bool preset_changed;   /* edit buffer was modified: rebuild audio */
    bool save_requested;
    bool save_as_requested;
    uint16_t save_as_position;
    char save_as_name[GP100_OG_EDIT_NAME_BYTES + 1u];
    bool recall_requested;
    uint16_t recall_position;
} gp100_og_edit_effect_t;

bool gp100_og_edit_is_address(uint32_t address);

/* Handles every command that needs only the edit buffer. `preset` is edited
 * in place (pass a copy); `effect` tells the caller what else to do. */
gp100_og_edit_result_t gp100_og_edit_handle(
    const gp100_sysex_view_t *request,
    gp100_preset_record_t *preset,
    uint16_t current_position,
    bool preset_modified,
    gp100_og_edit_effect_t *effect,
    uint8_t *response,
    size_t response_capacity,
    size_t *response_length);

/* names: count entries of GP100_OG_EDIT_NAME_BYTES each (NUL padded). */
bool gp100_og_edit_build_names(
    uint32_t address,
    uint8_t start,
    uint8_t count,
    const char names[][GP100_OG_EDIT_NAME_BYTES],
    uint8_t *response,
    size_t response_capacity,
    size_t *response_length);

/* Reply with only a status byte (used when the caller rejects a command). */
bool gp100_og_edit_build_status(
    uint32_t address,
    gp100_og_edit_status_t status,
    uint8_t *response,
    size_t response_capacity,
    size_t *response_length);

#ifdef __cplusplus
}
#endif

#endif
