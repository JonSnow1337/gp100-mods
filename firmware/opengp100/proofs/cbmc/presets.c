/* Proof: a preset record with any content never makes the firmware read or write outside its memory, and editing a valid one leaves
 * it valid.
 *
 * Each group (-DGROUP_x) includes the real source files, unchanged. A record is a piece of memory of exactly its size with any
 * content. Small functions are proved first; in the proofs of the larger ones a stand-in (_check) takes their place, which checks
 * its arguments and then returns anything that the first proof allows (presets.py says which). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <math.h>

bool nondet_bool(void);
uint8_t nondet_u8(void);
uint16_t nondet_u16(void);
uint32_t nondet_u32(void);
size_t nondet_size(void);
int nondet_int(void);
float nondet_float(void);

_Static_assert(sizeof(void *) == 4u && sizeof(size_t) == 4u && sizeof(long) == 4u && (char)-1 > 0 && sizeof(double) == 8u, "not the pedal's");
static void *fresh(size_t size) { return __CPROVER_allocate(size, 0); }

#define CHECK __CPROVER_assert
#define ASSUME __CPROVER_assume
/* Must fail in every proof (presets.py): a proof of code that never runs proves nothing. */
#define REACHED() CHECK(false, "REACH")

static void check_read(const void *from, size_t size) { CHECK(size == 0u || __CPROVER_r_ok(from, size), "READ: inside the memory"); }
static void any_bytes(void *to, size_t size)
{
    CHECK(size == 0u || __CPROVER_w_ok(to, size), "WRITE: inside the memory");
    if (size != 0u) __CPROVER_havoc_slice(to, size);
}

/* SMALL: 2 effects in the plain layout, 4 in the packed one, 2 knobs each, and a record of 138 bytes with the same fields in the same
 * order. FEW: only 4 effects. */
#ifdef THREE      /* 3 knobs each */
#include "preset_record_three.h"
#endif
#ifdef TWO        /* 2 effects with 3 knobs each */
#include "preset_record_two.h"
#endif
#ifdef FEW
#include "preset_record_few.h"
#endif
#ifdef SMALL
#include "preset_record_small.h"
#include "patch_chain_small.h"
#endif
#ifdef FIVE       /* 5 effect families (the fifth is the cabinet) with 2 knobs each */
#include "preset_record_five.h"
#endif
#ifdef SHORT      /* 6 presets in the list, of which 3 in the old format */
#include "preset_record_short.h"
#endif
#ifdef TINY       /* a record of 8 bytes, for its checksum */
#include "preset_record_tiny.h"
#endif
#include "storage/preset_record.h"
#include "storage/preset_normalize.h"

static gp100_preset_record_t *any_record(void) { return fresh(sizeof(gp100_preset_record_t)); }
static void check_record(const gp100_preset_record_t *preset) { check_read(preset, sizeof(*preset)); }

/* ------------------------------------------------------------------------------------------------ what other files answer
 * GROUP_rules proves that the real ones keep to this. The same question gets the same answer (__CPROVER_uninterpreted_). */
#if defined(GROUP_chain) || defined(GROUP_runtime) || defined(GROUP_record) || defined(GROUP_recall)
#include "audio/effects/effect_catalog.h"
#include "audio/effects/effect_processor.h"
#include "audio/effects/builder/fx_slots.h"
int __CPROVER_uninterpreted_index(unsigned family, uint32_t id);
uint32_t __CPROVER_uninterpreted_id(unsigned family, size_t algorithm);
size_t __CPROVER_uninterpreted_count(unsigned family, size_t algorithm);
uint8_t __CPROVER_uninterpreted_slot(unsigned family, size_t algorithm, size_t parameter);
size_t __CPROVER_uninterpreted_bytes(unsigned family, size_t algorithm);
bool __CPROVER_uninterpreted_available(unsigned family, size_t algorithm);

#ifdef SMALL
/* One function that can give every answer (the ids in a record are arbitrary): hundreds of questions to an unknown one are too many. */
#define __CPROVER_uninterpreted_index(family, id) ((id) % 128u < 64u ? (int)((id) % 128u) : -1)
#define __CPROVER_uninterpreted_id(family, algorithm) ((uint32_t)(algorithm) + 128u * (family))
#define __CPROVER_uninterpreted_bytes(family, algorithm) ((size_t)((algorithm) % 4u) << 22)
#endif
bool gp100_effect_available(gp100_effect_family_t family, size_t algorithm)
{
    return (unsigned)family < GP100_EFFECT_FAMILY_COUNT && algorithm < 64u && __CPROVER_uninterpreted_available(family, algorithm);
}
int gp100_effect_algorithm_index(gp100_effect_family_t family, uint32_t id)
{
    if ((unsigned)family >= GP100_EFFECT_FAMILY_COUNT) return -1;
    const int index = __CPROVER_uninterpreted_index(family, id);
    ASSUME(index >= -1 && index < 64);
    return index;
}
bool gp100_effect_algorithm_id(gp100_effect_family_t family, size_t algorithm, uint32_t *id)
{
    if (!gp100_effect_available(family, algorithm)) return false;
    *id = __CPROVER_uninterpreted_id(family, algorithm);
    ASSUME(gp100_effect_algorithm_index(family, *id) == (int)algorithm);
    return true;
}
size_t gp100_effect_parameter_count(gp100_effect_family_t family, size_t algorithm)
{
    if ((unsigned)family >= GP100_EFFECT_FAMILY_COUNT || algorithm >= 64u) return 0u;
    const size_t count = __CPROVER_uninterpreted_count(family, algorithm);
#ifdef SMALL
    ASSUME(count <= GP100_PARAMETERS_PER_FAMILY);
#else
    ASSUME(count <= GP100_EFFECT_MAX_PARAMETERS && (family != GP100_EFFECT_CABINET || count == 0u || count == GP100_CABINET_PARAMETER_COUNT));
#endif
    return count;
}
bool gp100_effect_parameter_storage_slot(gp100_effect_family_t family, size_t algorithm, size_t parameter, uint8_t *slot)
{
    if (parameter >= gp100_effect_parameter_count(family, algorithm)) return false;
    *slot = __CPROVER_uninterpreted_slot(family, algorithm, parameter);
    ASSUME(*slot < GP100_PARAMETERS_PER_FAMILY);
#ifndef SMALL
    ASSUME(family != GP100_EFFECT_CABINET || *slot == parameter + 1u);
#endif
    return true;
}
bool gp100_effect_parameter_rule(gp100_effect_family_t family, size_t algorithm, size_t parameter,
                                 const float stored[GP100_PARAMETERS_PER_FAMILY], gp100_parameter_rule_t *rule)
{
    uint8_t slot;
    if (stored != NULL) check_read(stored, GP100_PARAMETERS_PER_FAMILY * sizeof(float));
    any_bytes(rule, sizeof(*rule));
    if (!gp100_effect_parameter_storage_slot(family, algorithm, parameter, &slot) || nondet_bool()) return false;
    rule->storage_slot = slot;
    ASSUME(isfinite(rule->minimum) && isfinite(rule->maximum) && rule->minimum <= rule->maximum);
    return true;
}
uint16_t gp100_effect_tempo_sync_selector_slots(gp100_effect_family_t family, size_t algorithm)
{
    (void)family; (void)algorithm;
    const uint16_t slots = nondet_u16();
    ASSUME(slots < 1u << GP100_PARAMETERS_PER_FAMILY);
    return slots;
}
#endif

/* ------------------------------------------------------------------------------------------------ patch_chain.c */
#ifdef GROUP_chain
#ifdef SMALL
#define PEDAL_TARGET 0x64u
#else
#define PEDAL_TARGET 0x282u
#endif
const uint8_t gp100_extra_first[GP100_EFFECT_FAMILY_COUNT] = {23u, 20u, 51u, 2u, 60u, 3u, 29u, 13u, 10u};
static gp100_extra_effect_t an_extra;
const gp100_extra_effect_t *gp100_extra_find(gp100_effect_family_t family, size_t algorithm)
{
    CHECK((unsigned)family < GP100_EFFECT_FAMILY_COUNT, "FAMILY exists");
    (void)algorithm;
    an_extra.cost = nondet_u8();
    return nondet_bool() ? &an_extra : (const gp100_extra_effect_t *)NULL;
}
static gp100_fx_slot_info_t a_slot;
const gp100_fx_slot_info_t *gp100_fx_slot_info(unsigned slot) { (void)slot; a_slot.cost = nondet_u8(); return &a_slot; }
bool gp100_fx_slot_for_algorithm(size_t algorithm, unsigned *slot) { *slot = nondet_u8(); (void)algorithm; return nondet_bool(); }
/* No effect takes more than the whole pool. */
size_t gp100_effect_processor_state_size_for(gp100_effect_family_t family, size_t algorithm)
{
    const size_t bytes = __CPROVER_uninterpreted_bytes(family, algorithm);
    ASSUME(bytes <= 0x00e00000u);
    return bytes;
}
/* The checksum: fits the record it was made for, and no changed one (GROUP_record proves that it fits). `changed`: any byte. */
static gp100_preset_record_t stamped;
static bool is_stamped;
static size_t changed;
static void (*when_stamped)(const gp100_preset_record_t *record);
void gp100_preset_update_crc(gp100_preset_record_t *record)
{
    for (size_t i = 0u; i < 4u; ++i) record->bytes[GP100_PRESET_CRC_OFFSET + i] = nondet_u8();
    stamped = *record;
    is_stamped = true;
    if (when_stamped != NULL) when_stamped(record);
}
gp100_preset_validation_t gp100_preset_validate(const gp100_preset_record_t *record)
{
#ifdef SMALL
    unsigned different = 0u;
    for (size_t i = 0u; i < sizeof(*record); ++i) different |= record->bytes[i] ^ stamped.bytes[i];
    return different == 0u ? GP100_PRESET_VALID : GP100_PRESET_BAD_CRC;
#else
    return is_stamped && record->bytes[changed] == stamped.bytes[changed] ? GP100_PRESET_VALID : GP100_PRESET_BAD_CRC;
#endif
}
bool gp100_preset_set_expression_pedal_target(gp100_preset_record_t *record, gp100_expression_pedal_target_t target)
{
    if ((unsigned)target > GP100_EXPRESSION_PEDAL_EFFECT) return false;
    record->bytes[PEDAL_TARGET] = (uint8_t)target;
    record->bytes[PEDAL_TARGET + 1u] = 0u;
    return true;
}
bool gp100_preset_expression_pedal_target(const gp100_preset_record_t *record, gp100_expression_pedal_target_t *target)
{
    *target = (gp100_expression_pedal_target_t)record->bytes[PEDAL_TARGET];
    return record->bytes[PEDAL_TARGET] <= 1u && record->bytes[PEDAL_TARGET + 1u] == 0u;
}
bool gp100_preset_select_algorithm(gp100_preset_record_t *record, gp100_effect_family_t family, size_t algorithm)
{
    (void)record;
    return (unsigned)family < GP100_EFFECT_FAMILY_COUNT && algorithm < 64u && nondet_bool();
}
bool gp100_preset_parameter(const gp100_preset_record_t *record, gp100_effect_family_t family, size_t parameter, float *value)
{
    (void)record;
    CHECK((unsigned)family < GP100_EFFECT_FAMILY_COUNT && parameter < GP100_PARAMETERS_PER_FAMILY, "KNOB exists");
    *value = nondet_float();
    ASSUME(isfinite(*value));
    return true;
}
unsigned gp100_cabinet_second_choice(float knob) { (void)knob; return nondet_u8(); }

#ifdef SMALL
/* memmove, memcpy and memset of a record, byte by byte, for a length that is known: both sides are checked as the library does it. Its own ones take
 * five times the memory here. */
static void *shift_bytes(void *to, const void *from, size_t size)
{
    uint8_t old[GP100_PRESET_RECORD_SIZE];
    check_read(from, size);
    CHECK(size == 0u || __CPROVER_w_ok(to, size), "WRITE: inside the memory");
    for (size_t i = 0u; i < size; ++i) old[i] = ((const uint8_t *)from)[i];
    for (size_t i = 0u; i < size; ++i) ((uint8_t *)to)[i] = old[i];
    return to;
}
static void *fill_bytes(void *to, int value, size_t size)
{
    CHECK(size == 0u || __CPROVER_w_ok(to, size), "WRITE: inside the memory");
    for (size_t i = 0u; i < size; ++i) ((uint8_t *)to)[i] = (uint8_t)value;
    return to;
}
#define memmove shift_bytes
#define memcpy(to, from, size) (__builtin_types_compatible_p(__typeof__((to) + 0), uint8_t *) ? shift_bytes((to), (from), (size)) : memcpy((to), (from), (size)))
#define memset(to, value, size) fill_bytes((to), (value), (size))
#include "patch_chain_small.c"
#undef memmove
#undef memcpy
#undef memset
#else
#include "storage/patch_chain.c"
#endif

/* ---- the contracts of the small readers */
static bool length_ok(size_t offset, size_t length)
{
    return length == 0u || (length >= PACKED_HEADER && length <= PACKED_BLOCK_MAX && offset + length <= CHAIN_END);
}
static bool block_ok(const gp100_preset_record_t *preset, uint8_t id, const gp100_patch_block_t *block)
{
    if (block->id != id || id >= GP100_PATCH_MAX_BLOCKS || block->footswitches > GP100_PATCH_FOOTSWITCH_EXP ||
        (!is_packed(preset) && id >= GP100_PATCH_V1_BLOCKS)) return false;
    if (block->algorithm == GP100_PATCH_UNKNOWN_ALGORITHM) return (unsigned)block->family < 255u;
    if ((unsigned)block->family >= GP100_EFFECT_FAMILY_COUNT || block->algorithm >= 64u) return false;
    for (size_t i = 0u; i < GP100_PARAMETERS_PER_FAMILY; ++i) if (!isfinite(block->parameters[i])) return false;
    return true;
}
size_t length_check(const gp100_preset_record_t *preset, size_t offset)
{
    check_record(preset);
    CHECK(offset <= CHAIN_END, "OFFSET inside the chain's place");
    const size_t length = nondet_size();
    ASSUME(length_ok(offset, length));
    return length;
}
size_t position_check(const gp100_preset_record_t *preset, size_t position)
{
    check_record(preset);
    const size_t offset = nondet_size();
    ASSUME(offset == 0u || (position <= PACKED_BYTES / PACKED_HEADER && offset >= PACKED_START + PACKED_HEADER * position && offset <= CHAIN_END));
    ASSUME(position != 0u || offset == PACKED_START);
    return offset;
}
size_t id_check(const gp100_preset_record_t *preset, uint8_t id)
{
    check_record(preset);
    const size_t offset = nondet_size();
    ASSUME(offset == 0u || (offset >= PACKED_START && offset <= CHAIN_END && packed_length(preset, offset) != 0u && preset->bytes[offset + 1u] >> 3 == id));
    return offset;
}
bool toe_check(const gp100_preset_record_t *preset, uint8_t id) { check_record(preset); (void)id; return nondet_bool(); }
void leftovers_check(gp100_patch_block_t *block)
{
    check_read(block, sizeof(*block));
    if (nondet_bool()) return;
    for (size_t i = 2u; i < GP100_PARAMETERS_PER_FAMILY && i <= GP100_CABINET_PARAMETER_COUNT; ++i) block->parameters[i] = 0.0f;
}
bool block_check(const gp100_preset_record_t *preset, uint8_t id, gp100_patch_block_t *block)
{
    gp100_patch_block_t any;
    check_record(preset);
    ASSUME(block_ok(preset, id, &any));
    *block = any;
    return nondet_bool();
}
/* The id is the one asked for also when it says no, so that it stays known in the small cases. */
bool known_block_check(const gp100_preset_record_t *preset, uint8_t id, gp100_patch_block_t *block)
{
    gp100_patch_block_t any;
    check_record(preset);
    any.id = id;
    ASSUME(block_ok(preset, id, &any) || id >= GP100_PATCH_MAX_BLOCKS);
    *block = any;
    block->id = id;
    return nondet_bool();
}
unsigned word_check(uint32_t bits, bool exact) { (void)bits; (void)exact; return nondet_u16(); }
unsigned cpu_check(const gp100_preset_record_t *preset) { check_record(preset); return nondet_u16(); }

/* ---- the small readers, for any record */
void proof_length(void)
{
    const gp100_preset_record_t *preset = any_record();
    const size_t offset = nondet_size();
    ASSUME(offset <= CHAIN_END);
    const size_t length = packed_length(preset, offset);
    REACHED();
    CHECK(length_ok(offset, length), "LENGTH: a whole block inside the chain's place");
}
void proof_position(void)
{
    const gp100_preset_record_t *preset = any_record();
    const size_t position = nondet_size();
    const size_t offset = packed_at_position(preset, position);
    REACHED();
    CHECK(offset == 0u || (offset >= PACKED_START + PACKED_HEADER * position && offset <= CHAIN_END), "OFFSET inside the chain's place");
    CHECK(offset == 0u || position <= PACKED_BYTES / PACKED_HEADER, "POSITION: no more blocks than fit");
    CHECK(position != 0u || offset == PACKED_START, "OFFSET of the first one");
}
void proof_id(void)
{
    const gp100_preset_record_t *preset = any_record();
    const uint8_t id = nondet_u8();
    const size_t offset = packed_at_id(preset, id);
    REACHED();
    CHECK(offset == 0u || (offset >= PACKED_START && offset + PACKED_HEADER <= CHAIN_END && preset->bytes[offset + 1u] >> 3 == id), "OFFSET of this effect");
}
void proof_block(void)
{
    const gp100_preset_record_t *preset = any_record();
    const uint8_t id = nondet_u8();
    gp100_patch_block_t block;
    if (read_block(preset, id, &block)) { REACHED(); CHECK(block_ok(preset, id, &block), "BLOCK: everything in it is in range"); }
}
void proof_block_at(void)
{
    const gp100_preset_record_t *preset = any_record();
    const size_t position = nondet_size();
    gp100_patch_block_t block;
    if (gp100_patch_block_at(preset, position, &block))
    {
        REACHED();
        CHECK(position < GP100_PATCH_MAX_BLOCKS && position < gp100_patch_count(preset) && block_ok(preset, block.id, &block), "BLOCK: everything in it is in range");
    }
}
void proof_links(void)
{
    const gp100_preset_record_t *preset = any_record();
    gp100_patch_expression_t link, links[GP100_PATCH_EXPRESSION_LINKS];
    if (read_link(preset, nondet_size(), &link)) REACHED();
    CHECK(read_links(preset, links) <= GP100_PATCH_EXPRESSION_LINKS, "LINKS: no more than there are");
    (void)toe_switches(preset, nondet_u8());
    (void)expression_targets(preset, nondet_u8());
}
void proof_knob_switches(void)
{
    gp100_preset_record_t *preset = any_record();
    gp100_patch_knob_switch_t one;
    const size_t index = nondet_size();
    if (read_knob_switch(preset, index, &one))
    {
        REACHED();
        CHECK(index < GP100_PATCH_KNOB_SWITCHES && one.block_id <= KNOB_SWITCH_ID && one.footswitch < GP100_STOMP_FOOTSWITCH_COUNT, "SWITCH exists");
        write_knob_switch(preset, index, nondet_bool() ? &one : NULL);
    }
    drop_knob_switches(preset, nondet_u8());
}

/* ---- the writers, for any record */
static size_t needed;       /* what the caller knows: the chain reaches at least to here */
size_t used_check(const gp100_preset_record_t *preset, size_t position)
{
    const size_t used = position_check(preset, position);
    ASSUME(used == 0u || used >= needed);
    return used;
}
size_t declared_check(gp100_effect_family_t family, int algorithm)
{
    (void)family; (void)algorithm;
    const size_t slots = nondet_size();
    ASSUME(slots <= GP100_PARAMETERS_PER_FAMILY);
    return slots;
}
float value_check(unsigned word)
{
    (void)word;
    const float value = nondet_float();
    ASSUME(isfinite(value));
    return value;
}
size_t encode_check(uint8_t out[PACKED_BLOCK_MAX], unsigned family_byte, unsigned flags, unsigned id, uint32_t algorithm,
                    const uint32_t knobs[GP100_PARAMETERS_PER_FAMILY], size_t minimum, bool exact)
{
    (void)family_byte; (void)flags; (void)id; (void)algorithm; (void)exact;
    check_read(knobs, GP100_PARAMETERS_PER_FAMILY * 4u);
    CHECK(minimum <= GP100_PARAMETERS_PER_FAMILY, "KNOBS: no more than there are");
    any_bytes(out, PACKED_BLOCK_MAX);
    const size_t length = nondet_size();
    ASSUME(length >= PACKED_HEADER && length <= PACKED_BLOCK_MAX);
    return length;
}
void proof_word(void)
{
    const unsigned word = knob_word(nondet_u32(), nondet_bool());
    const float value = knob_value(nondet_u16());
    REACHED();
    CHECK(word <= UINT16_MAX && isfinite(value), "WORD: two bytes, and every one is a number");
}
void proof_declared(void)
{
    const size_t slots = declared_slots((gp100_effect_family_t)nondet_u32(), nondet_int());
    REACHED();
    CHECK(slots <= GP100_PARAMETERS_PER_FAMILY, "KNOBS: no more than there are");
}
void proof_encode(void)
{
    static gp100_preset_record_t preset;
    uint32_t knobs[GP100_PARAMETERS_PER_FAMILY];
    uint8_t data[PACKED_BLOCK_MAX];
    const unsigned family = nondet_u8(), flags = nondet_u8(), id = nondet_u8();
    const size_t minimum = nondet_size();
    ASSUME(family >= 1u && family <= GP100_EFFECT_FAMILY_COUNT && flags < 8u && id < 32u && minimum <= GP100_PARAMETERS_PER_FAMILY);
    const size_t length = packed_encode(data, family, flags, id, nondet_u32(), knobs, minimum, nondet_bool());
    REACHED();
    CHECK(length >= PACKED_HEADER && length <= PACKED_BLOCK_MAX, "LENGTH: fits its place");
    memcpy(&preset.bytes[PACKED_START], data, sizeof(data));
    CHECK(packed_length(&preset, PACKED_START) == length && data[1] >> 3 == id && (data[0] & 15u) == family, "BLOCK: reads back as it was written");
}
void proof_fitting(void)
{
    uint32_t knobs[GP100_PARAMETERS_PER_FAMILY];
    uint8_t data[PACKED_BLOCK_MAX];
    const size_t room = nondet_size();
    const size_t length = encode_fitting(data, nondet_u8(), nondet_u8(), nondet_u8(), nondet_u32(), knobs, room);
    REACHED();
    CHECK(length <= room && length <= PACKED_BLOCK_MAX, "LENGTH: fits the room");
}
void proof_splice(void)
{
    gp100_preset_record_t *preset = any_record();
    const size_t offset = nondet_size(), old_length = nondet_size(), length = nondet_size();
    ASSUME(offset >= PACKED_START && offset <= CHAIN_END && old_length <= PACKED_BLOCK_MAX && length <= PACKED_BLOCK_MAX);
    needed = offset + old_length;
    if (packed_splice(preset, offset, old_length, length != 0u ? fresh(length) : NULL, length)) REACHED();
}
void proof_write_links(void)
{
    gp100_preset_record_t *preset = any_record();
    gp100_patch_expression_t links[GP100_PATCH_EXPRESSION_LINKS];
    const size_t count = nondet_size();
    ASSUME(count <= GP100_PATCH_EXPRESSION_LINKS);
    write_links(preset, links, count);
    REACHED();
    set_toe_switch(preset, nondet_u8());
    drop_links(preset, nondet_size(), nondet_u8(), nondet_u8());
}
void proof_flags(void)
{
    gp100_preset_record_t *preset = any_record();
    uint8_t *flags = flags_byte(preset, nondet_u8());
    if (flags != NULL) { REACHED(); *flags ^= 1u; }
}
void proof_leftovers(void)
{
    gp100_patch_block_t block;
    ASSUME(block.algorithm < 64u);
    drop_cabinet_leftovers(&block);
    REACHED();
}
void proof_targets(void)
{
    gp100_preset_record_t *preset = any_record();
    gp100_patch_expression_t link;
    gp100_patch_knob_switch_t one;
    gp100_patch_block_t block;
    if (gp100_patch_expression_at(preset, nondet_size(), &link, &block))
    {
        REACHED();
        CHECK(link.block_id == block.id && link.parameter < GP100_PARAMETERS_PER_FAMILY, "LINK to a knob that exists");
    }
    if (gp100_patch_knob_switch_at(preset, nondet_size(), &one, &block))
        CHECK(one.block_id == block.id && one.parameter < GP100_PARAMETERS_PER_FAMILY, "SWITCH of a knob that exists");
    (void)gp100_patch_expression_get(preset, &link, &block);
    CHECK(gp100_patch_expression_find(preset, nondet_u8(), nondet_u8()) <= GP100_PATCH_EXPRESSION_LINKS, "LINK exists");
    CHECK(gp100_patch_knob_switch_find(preset, nondet_u8(), nondet_u8()) <= GP100_PATCH_KNOB_SWITCHES, "SWITCH exists");
    (void)gp100_patch_knob_switch_state(preset);
}
void proof_midi_switch(void)
{
    gp100_preset_record_t *preset = any_record();
    (void)gp100_patch_midi_switch(preset, nondet_u8());
    if (gp100_patch_set_midi_switch(preset, nondet_u8(), nondet_u32())) REACHED();
}
void proof_init(void) { gp100_preset_record_t *preset = any_record(); gp100_patch_init(preset); REACHED(); CHECK(gp100_patch_count(preset) == 0u, "EMPTY"); }

/* ---- the charges and limits */
unsigned cost_check(const gp100_patch_block_t *block)
{
    CHECK((unsigned)block->family < GP100_EFFECT_FAMILY_COUNT, "FAMILY exists");
    return nondet_u8();
}
/* The same effect is the same at every look, as long as the record does not change. */
unsigned __CPROVER_uninterpreted_family(unsigned id);
uint16_t __CPROVER_uninterpreted_algorithm(unsigned id);
bool same_block_check(const gp100_preset_record_t *preset, uint8_t id, gp100_patch_block_t *block)
{
    const bool there = block_check(preset, id, block);
    ASSUME((unsigned)block->family == __CPROVER_uninterpreted_family(id) && block->algorithm == __CPROVER_uninterpreted_algorithm(id));
    return there;
}
bool block_at_check(const gp100_preset_record_t *preset, size_t position, gp100_patch_block_t *block)
{
    if (position >= GP100_PATCH_MAX_BLOCKS || position >= gp100_patch_count(preset)) return false;
    return same_block_check(preset, nondet_u8(), block);
}
void proof_cost(void)
{
    gp100_patch_block_t block;
    (void)gp100_patch_effect_cpu_cost((gp100_effect_family_t)nondet_u32(), nondet_size());
    ASSUME((unsigned)block.family < GP100_EFFECT_FAMILY_COUNT);
    (void)cpu_cost(&block);
    REACHED();
}
void proof_chain_cpu(void)
{
    const gp100_preset_record_t *preset = any_record();
    (void)gp100_patch_chain_cpu(preset);
    REACHED();
}
void proof_slot_cost(void)
{
    static gp100_effect_slot_state_t slots[GP100_PATCH_MAX_BLOCKS];
    __CPROVER_havoc_object(slots);
    const size_t index = nondet_size();
    ASSUME(index < GP100_PATCH_MAX_BLOCKS);
    (void)gp100_patch_slot_cpu_cost(slots, index);
    REACHED();
    CHECK(gp100_patch_fast_cabinet(slots) <= GP100_PATCH_MAX_BLOCKS, "SLOT exists");
}
unsigned slot_cost_check(const gp100_effect_slot_state_t slots[GP100_PATCH_MAX_BLOCKS], size_t index)
{
    CHECK(index < GP100_PATCH_MAX_BLOCKS, "SLOT exists");
    (void)slots;
    return nondet_u8();
}
void proof_shed(void)
{
    static gp100_effect_slot_state_t slots[GP100_PATCH_MAX_BLOCKS];
    __CPROVER_havoc_object(slots);
    CHECK(gp100_patch_shed_slots(slots, nondet_u32()) <= GP100_PATCH_MAX_BLOCKS, "SHED: no more than there are");
    REACHED();
}
void proof_limits(void)
{
    const uint8_t *limits = fresh(3u);
    (void)gp100_patch_set_budgets(nondet_u32(), nondet_u32());
    gp100_patch_restore_limits(limits);
    REACHED();
    CHECK(s_budget_standalone >= 8u && s_budget_standalone <= CPU_BUDGET_STANDALONE && s_budget_usb_audio >= 8u && s_budget_usb_audio <= s_budget_standalone, "LIMITS in range");
}
bool any_loader(void *context, uint16_t position, gp100_preset_record_t *preset)
{
    (void)context; (void)position;
    any_bytes(preset, sizeof(*preset));
    return nondet_bool();
}
void proof_usage(void)
{
    const uint16_t count = nondet_u16();
    const size_t capacity = nondet_size();
    ASSUME(count <= 2u && capacity <= 2u);
    CHECK(gp100_patch_modulation_usage(any_loader, count, nondet_u16(), fresh(capacity * 2u), capacity) <= capacity, "FOUND: no more than asked for");
    REACHED();
}

/* ---- a valid chain, in one pass from front to end. proof_valid: the same as the firmware's own gp100_patch_validate_stored */
static bool knobs_finite(const uint8_t *at, size_t count)
{
    for (size_t i = 0u; i < GP100_PARAMETERS_PER_FAMILY && i < count; ++i) {
        const bool exact = (at[0] | at[1] << 8) == KNOB_FLOAT;
        if (exact && (at[4] & 0x80u) != 0u && (at[5] & 0x7fu) == 0x7fu) return false;
        at += exact ? 6u : 2u;
    }
    return true;
}
static bool chain_ok(const gp100_preset_record_t *preset)
{
    const uint8_t *bytes = preset->bytes;
    const size_t count = bytes[CHAIN_COUNT];
    uint32_t seen = 0u, memory = 0u;
    if (bytes[CHAIN_MAGIC] != 'O' || bytes[CHAIN_MAGIC + 1] != 'G' || (bytes[CHAIN_HEADER] != 1u && bytes[CHAIN_HEADER] != 2u)) return false;
    if (bytes[CHAIN_HEADER] == 2u) {
        size_t offset = PACKED_START;
        if (count <= GP100_PATCH_V1_BLOCKS || count > GP100_PATCH_MAX_BLOCKS) return false;
        for (size_t i = 0u; i < count; ++i) {
            const size_t length = packed_length(preset, offset);
            if (length == 0u) return false;
            const gp100_effect_family_t family = (gp100_effect_family_t)((bytes[offset] & 15u) - 1u);
            const int algorithm = gp100_effect_algorithm_index(family, read_word(&bytes[offset + 2u]));
            if ((seen >> (bytes[offset + 1u] >> 3) & 1u) != 0u || (algorithm >= 0 && !knobs_finite(&bytes[offset + PACKED_HEADER], bytes[offset] >> 4))) return false;
            seen |= 1u << (bytes[offset + 1u] >> 3);
            memory += algorithm >= 0 ? gp100_patch_state_bytes(family, (size_t)algorithm) : 0u;
            offset += length;
        }
        unsigned rest = 0u;
        for (; offset < CHAIN_END; ++offset) rest |= bytes[offset];
        if (rest != 0u) return false;
    } else {
        if (count > GP100_PATCH_V1_BLOCKS) return false;
        for (size_t i = 0u; i < count; ++i) {
            const uint8_t id = bytes[CHAIN_ORDER + i];
            if (id >= GP100_PATCH_V1_BLOCKS || (seen >> id & 1u) != 0u) return false;
            seen |= 1u << id;
        }
        for (size_t id = 0u; id < GP100_PATCH_V1_BLOCKS; ++id) {
            const uint8_t *record = &bytes[block_offset(id)];
            if ((record[0] != 0u) != ((seen >> id & 1u) != 0u)) return false;
            if (record[0] == 0u) continue;
            const gp100_effect_family_t family = (gp100_effect_family_t)(record[0] - 1u);
            const int algorithm = gp100_effect_algorithm_index(family, read_word(record + BLOCK_ALGORITHM));
            if (record[1] > 7u) return false;
            for (size_t k = 0u; algorithm >= 0 && k < GP100_PARAMETERS_PER_FAMILY; ++k)
                if ((record[BLOCK_PARAMETERS + 4u * k + 2u] & 0x80u) != 0u && (record[BLOCK_PARAMETERS + 4u * k + 3u] & 0x7fu) == 0x7fu) return false;
            memory += algorithm >= 0 ? gp100_patch_state_bytes(family, (size_t)algorithm) : 0u;
        }
    }
    return memory <= GP100_PATCH_DSP_BYTES;
}
/* ---- the edits. Never outside the record for any content, and a valid preset stays valid (or as it was) */
static gp100_preset_record_t the_record;
static gp100_preset_record_t *const edited = &the_record;
static bool was_valid;
static void kept_valid(const gp100_preset_record_t *record);
static void begin_edit(void)
{
    changed = nondet_size();
    ASSUME(changed < sizeof(*edited));
    stamped = *edited;      /* as if its checksum were correct */
    is_stamped = true;
    when_stamped = kept_valid;
}
/* proof_valid: the firmware's check and chain_ok say the same. */
gp100_patch_result_t chain_ok_check(const gp100_preset_record_t *preset)
{
    return !chain_ok(preset) ? GP100_PATCH_INVALID : nondet_bool() ? GP100_PATCH_CPU_LIMIT : GP100_PATCH_OK;
}
/* Every edit that changes something ends with a new checksum: then the preset must be valid. A change without one shows afterwards. (Asked
 * here, because afterwards "refused" and "done" are one state to the solver.) */
static void kept_valid(const gp100_preset_record_t *record) { REACHED(); if (was_valid) CHECK(chain_ok(record), "VALID before the edit, so valid after it"); }
static void after_edit(void) { CHECK(gp100_preset_validate(edited) == GP100_PRESET_VALID, "CHECKSUM made for what is there now"); }
/* gp100_patch_insert and gp100_patch_replace change the preset only when the firmware's own check (chain_ok_check) agrees: what is there
 * afterwards is valid by that. */
static void commits(void) { when_stamped = NULL; }
static gp100_effect_family_t any_family(void) { return (gp100_effect_family_t)nondet_u32(); }
/* In the small cases: the family shares a byte with the number of knobs, which must be known. */
#define A_FAMILY GP100_EFFECT_MODULATION
/* The packed chain in every shape: each block with a short knob, an exact one, or broken. Everything else in the
 * record can be anything: ids, flags, effects, exact values, what lies behind the chain. 0 = the same as another shape. */
enum { REPEATED, WHOLE, BROKEN };
static int make_shape(unsigned shape, size_t count)
{
    uint8_t *bytes = edited->bytes;
    size_t offset = PACKED_START;
    __CPROVER_havoc_object(edited);
    bytes[CHAIN_HEADER] = 2u;
    bytes[CHAIN_COUNT] = (uint8_t)count;
    bytes[CHAIN_MAGIC] = 'O';
    bytes[CHAIN_MAGIC + 1] = 'G';
    for (size_t i = 0u; i < count; ++i) {
        const unsigned kind = shape >> 2u * i & 3u, length = kind == 0u ? 8u : 12u;
        if (kind == 3u) return REPEATED;
        if (offset + length > CHAIN_END || kind == 2u) {
            bytes[offset < CHAIN_END ? offset : CHAIN_END - 1u] = 0u;
            return shape >> 2u * i == 2u ? BROKEN : REPEATED;
        }
        bytes[offset] = (uint8_t)(16u + i + 1u);
        bytes[offset + 6u] = kind == 0u ? 0x34u : 0u;
        bytes[offset + 7u] = kind == 0u ? 0x12u : 0xe0u;
        offset += length;
    }
    return shape >> 2u * count == 0u ? WHOLE : REPEATED;
}
/* What an edit writes: a knob as a short word or as its exact four bytes; each case has one of them. */
static unsigned the_word;
unsigned one_word_check(uint32_t bits, bool exact) { (void)bits; (void)exact; return the_word; }
size_t all_slots_check(gp100_effect_family_t family, int algorithm) { (void)family; (void)algorithm; return GP100_PARAMETERS_PER_FAMILY; }
#define WORDS(edit) EACH(word, 2u, the_word = word == 0u ? 0x1234u : KNOB_FLOAT; edit)
/* Every case on its own: what follows a case is cut off, so that the solver never sees two at once. */
#define SHAPES(count, whole, broken) \
    const unsigned chosen = nondet_u32(); \
    for (unsigned shape = 0u; shape < 1u << 2u * (count); ++shape) if (chosen == shape) { \
        const int kind = make_shape(shape, (count)); \
        begin_edit(); \
        was_valid = kind == WHOLE && chain_ok(edited); \
        if (kind == WHOLE) { whole; } else if (kind == BROKEN) { broken; after_edit(); } \
        ASSUME(false); \
    }
#define EACH(variable, count, edit) { const unsigned any_##variable = nondet_u32(); \
    for (unsigned variable = 0u; variable < (count); ++variable) if (any_##variable == variable) { edit; ASSUME(false); } }
void proof_move(void)
{
    SHAPES(3u, EACH(from, 3u, EACH(to, 3u, if (from != to) { gp100_patch_move(edited, from, to); after_edit(); })),
           gp100_patch_move(edited, nondet_size(), nondet_size()))
}
void proof_remove(void) { SHAPES(3u, EACH(position, 3u, gp100_patch_remove(edited, position); after_edit()), gp100_patch_remove(edited, nondet_size())) }
void proof_remove_long(void) { SHAPES(4u, EACH(position, 4u, gp100_patch_remove(edited, position); after_edit()), (void)0) }
void proof_insert(void)
{
    SHAPES(3u, EACH(position, 4u, WORDS(commits(); gp100_patch_insert(edited, position, A_FAMILY, nondet_size()); REACHED(); after_edit())),
           gp100_patch_insert(edited, nondet_size(), any_family(), nondet_size()))
}

/* The plain layout (version 1, up to 2 effects here): every order, everything else any. */
static bool make_plain(unsigned order)
{
    uint8_t *bytes = edited->bytes;
    __CPROVER_havoc_object(edited);
    bytes[CHAIN_HEADER] = 1u;
    bytes[CHAIN_MAGIC] = 'O';
    bytes[CHAIN_MAGIC + 1] = 'G';
    bytes[CHAIN_COUNT] = order == 0u ? 0u : order < 3u ? 1u : 2u;
    if (order != 0u) bytes[CHAIN_ORDER] = order == 1u || order == 3u ? 0u : 1u;
    if (order >= 3u) bytes[CHAIN_ORDER + 1] = order == 3u ? 1u : 0u;
    if (order == 1u || order >= 3u) bytes[block_offset(0u)] = 1u;
    if (order >= 2u) bytes[block_offset(1u)] = 2u;
    begin_edit();
    was_valid = chain_ok(edited);
    return true;
}
static void fix_ids(void)   /* so that it is known which block an id means: 2, 0 and 3 from the front */
{
    size_t offset = PACKED_START;
    for (unsigned i = 0u; i < 3u; ++i) {
        const size_t length = packed_length(edited, offset);
        if (length == 0u) return;
        edited->bytes[offset + 1u] = (uint8_t)((i == 0u ? 2u : i == 1u ? 0u : 3u) << 3 | 1u);
        offset += length;
    }
}
#define KEEP(name, ...) \
    static void do_##name(void) { WORDS(__VA_ARGS__; after_edit()) } \
    void proof_##name(void) { \
        const unsigned order = nondet_u32(); \
        for (unsigned each = 0u; each < 5u; ++each) if (order == each && make_plain(each)) { do_##name(); ASSUME(false); } \
        SHAPES(3u, fix_ids(); begin_edit(); was_valid = chain_ok(edited); do_##name(), (void)0) \
    }
static gp100_patch_block_t a_change(void)
{
    gp100_patch_block_t block;
    const unsigned id = nondet_u32();
    ASSUME(id < 4u);
    block.id = (uint8_t)id;
    return block;
}
/* One proof for each effect that can be meant. */
#define UPDATE(id_) gp100_patch_block_t block = a_change(); block.id = (id_); gp100_patch_update(edited, &block)
KEEP(keep_update_0, UPDATE(0u))
KEEP(keep_update_2, UPDATE(2u))
KEEP(keep_update_3, UPDATE(3u))
KEEP(keep_footswitch, gp100_patch_toggle_footswitch(edited, nondet_bool() ? 1u : 0u))
KEEP(keep_midi_apply, gp100_patch_apply_midi_switch(edited, nondet_u32(), nondet_bool()))
KEEP(keep_midi_set, gp100_patch_set_midi_switch(edited, 0u, nondet_u32()))
KEEP(keep_expression, gp100_patch_expression_t link; link.block_id = 0u; gp100_patch_expression_set_at(edited, nondet_size(), nondet_bool() ? &link : NULL))
KEEP(keep_switch_set, gp100_patch_knob_switch_set(edited, 0u, nondet_u8(), nondet_u8(), nondet_float()))
void proof_replace(void) { SHAPES(3u, EACH(position, 3u, WORDS(commits(); gp100_patch_replace(edited, position, A_FAMILY, nondet_size()); REACHED(); after_edit())), (void)0) }
#define PLAIN(orders, count, edit) \
    const unsigned order = nondet_u32(); \
    for (unsigned each = 0u; each < (orders); ++each) if (order == each) { make_plain(each); EACH(place, count, edit; after_edit()) ASSUME(false); }
void proof_insert_plain(void) { PLAIN(3u, 2u, gp100_patch_insert(edited, place, A_FAMILY, nondet_size())) }
void proof_insert_third(void)      /* the plain layout is full: it becomes a packed one */
{
    const unsigned order = nondet_u32();
    for (unsigned each = 3u; each < 5u; ++each) if (order == each) {
        make_plain(each);
        EACH(place, 3u, WORDS(commits(); gp100_patch_insert(edited, place, A_FAMILY, nondet_size()); REACHED(); after_edit()))
        ASSUME(false);
    }
}
void proof_remove_plain(void) { PLAIN(5u, 2u, gp100_patch_remove(edited, place)) }
void proof_move_plain(void) { PLAIN(5u, 2u, gp100_patch_move(edited, place, 1u - place)) }
/* A preset of the fork: 3 blocks of 4 bytes and a value of 2 bytes or none. */
void proof_import(void)
{
    const unsigned chosen = nondet_u32();
    for (unsigned shape = 0u; shape < 8u; ++shape) if (chosen == shape) {
        size_t from = PACKED_START;
        __CPROVER_havoc_object(edited);
        edited->bytes[CHAIN_HEADER] = 2u;
        edited->bytes[CHAIN_COUNT] = 3u;
        edited->bytes[CHAIN_MAGIC] = 'O';
        edited->bytes[CHAIN_MAGIC + 1] = 'G';
        for (unsigned i = 0u; i < 3u; ++i) {
            edited->bytes[from + 1u] = (uint8_t)(i + 1u + ((shape >> i & 1u) << 4));
            from += 4u + 2u * (shape >> i & 1u);
        }
        begin_edit();
        was_valid = true;       /* so that the result must be */
        WORDS((void)gp100_patch_import(edited); after_edit())
        ASSUME(false);
    }
}
/* The firmware's own check says the same. */
void proof_valid(void)
{
    const unsigned order = nondet_u32();
    for (unsigned each = 0u; each < 5u; ++each) if (order == each && make_plain(each)) {
        REACHED();
        CHECK(gp100_patch_validate_stored(edited) == was_valid, "VALID means the same here and in the firmware");
        ASSUME(false);
    }
    SHAPES(3u, CHECK(gp100_patch_validate_stored(edited) == was_valid, "VALID means the same here and in the firmware"),
           CHECK(!gp100_patch_validate_stored(edited), "BROKEN is never valid"))
}

/* ---- any content, any count (0 to 255), at full size: inside the record's memory */
bool any_block_at_check(const gp100_preset_record_t *preset, size_t position, gp100_patch_block_t *block)
{
    if (position >= GP100_PATCH_MAX_BLOCKS || position >= gp100_patch_count(preset)) return false;
    return block_check(preset, nondet_u8(), block);
}
/* The library's own for a place that is not known takes all the memory there is. What was there stays: that is not what this proof is about. */
void *memset_check(void *to, int value, size_t size) { (void)value; CHECK(__CPROVER_w_ok(to, size), "WRITE: inside the memory"); return to; }
/* The plain layout: 8 places. */
bool plain_check(const gp100_preset_record_t *preset) { check_record(preset); return false; }
bool plain_block_at_check(const gp100_preset_record_t *preset, size_t position, gp100_patch_block_t *block)
{
    return position < GP100_PATCH_V1_BLOCKS && any_block_at_check(preset, position, block);
}
uint8_t *flags_check(gp100_preset_record_t *preset, uint8_t id)
{
    (void)id;
    const size_t at = nondet_size();
    ASSUME(at >= PACKED_START && at < CHAIN_END);
    return nondet_bool() ? &preset->bytes[at] : (uint8_t *)NULL;
}
bool write_block_check(gp100_preset_record_t *preset, const gp100_patch_block_t *block, uint32_t algorithm)
{
    (void)algorithm;
    check_read(block, sizeof(*block));
    CHECK(is_packed(preset) || block->id < GP100_PATCH_V1_BLOCKS, "PLACE of a block that exists");
    any_bytes(&preset->bytes[PACKED_START], PACKED_BYTES);
    return nondet_bool();
}
gp100_patch_result_t validate_check(const gp100_preset_record_t *preset)
{
    check_record(preset);
    const unsigned result = nondet_u8();
    ASSUME(result <= GP100_PATCH_INVALID);
    return (gp100_patch_result_t)result;
}
bool layout_check(const gp100_preset_record_t *preset) { check_record(preset); return nondet_bool() && gp100_patch_count(preset) <= GP100_PATCH_MAX_BLOCKS; }
bool pack_check(gp100_preset_record_t *preset)
{
    CHECK(gp100_patch_count(preset) <= GP100_PATCH_V1_BLOCKS, "COUNT of the plain layout");
    any_bytes(&preset->bytes[PACKED_START], PACKED_BYTES);
    preset->bytes[CHAIN_HEADER] = 2u;
    return nondet_bool();
}
/* A block that was found, and the chain's end: proof_walk shows that the block lies before the end. */
static size_t found_at, found_length;
size_t walk_id_check(const gp100_preset_record_t *preset, uint8_t id)
{
    check_record(preset);
    (void)id;
    found_at = nondet_size();
    found_length = nondet_size();
    ASSUME(found_at == 0u || (found_at >= PACKED_START && found_at <= CHAIN_END && found_length != 0u && length_ok(found_at, found_length)));
    return found_at;
}
size_t walk_end_check(const gp100_preset_record_t *preset, size_t position)
{
    const size_t end = position_check(preset, position);
    ASSUME(end == 0u || found_at == 0u || found_at + found_length <= end);
    return end;
}
size_t walk_length_check(const gp100_preset_record_t *preset, size_t offset)
{
    check_record(preset);
    CHECK(offset == found_at && offset != 0u, "LENGTH of the block that was found");
    return found_length;
}
size_t fitting_check(uint8_t out[PACKED_BLOCK_MAX], unsigned family_byte, unsigned flags, unsigned id, uint32_t algorithm,
                     const uint32_t knobs[GP100_PARAMETERS_PER_FAMILY], size_t room)
{
    (void)family_byte; (void)flags; (void)id; (void)algorithm;
    check_read(knobs, GP100_PARAMETERS_PER_FAMILY * 4u);
    any_bytes(out, PACKED_BLOCK_MAX);
    const size_t length = nondet_size();
    ASSUME(length == 0u || (length >= PACKED_HEADER && length <= PACKED_BLOCK_MAX && length <= room));
    return length;
}
size_t __CPROVER_uninterpreted_length(size_t offset);
size_t steady_length_check(const gp100_preset_record_t *preset, size_t offset)
{
    check_record(preset);
    const size_t length = __CPROVER_uninterpreted_length(offset);
    ASSUME(length_ok(offset, length));
    return length;
}
/* proof_splice; that the place lies in the chain, proof_insert shows with the real one. */
bool splice_check(gp100_preset_record_t *preset, size_t offset, size_t old_length, const uint8_t *data, size_t length)
{
    CHECK(offset >= PACKED_START && offset + old_length <= CHAIN_END && old_length <= PACKED_BLOCK_MAX && length <= PACKED_BLOCK_MAX, "PLACE in the chain");
    check_read(data, length);
    any_bytes(&preset->bytes[PACKED_START], PACKED_BYTES);
    return nondet_bool();
}
void drop_switches_check(gp100_preset_record_t *preset, uint8_t id)
{
    (void)id;
    any_bytes(&preset->bytes[KNOB_SWITCH_START], KNOB_SWITCH_END - KNOB_SWITCH_START);
}
/* What proof_write_links, proof_any_update and proof_any_switch_remove show. */
size_t read_links_check(const gp100_preset_record_t *preset, gp100_patch_expression_t links[GP100_PATCH_EXPRESSION_LINKS])
{
    check_record(preset);
    any_bytes(links, GP100_PATCH_EXPRESSION_LINKS * sizeof(*links));
    const size_t count = nondet_size();
    ASSUME(count <= GP100_PATCH_EXPRESSION_LINKS);
    return count;
}
void write_links_check(gp100_preset_record_t *preset, const gp100_patch_expression_t *links, size_t count)
{
    CHECK(count <= GP100_PATCH_EXPRESSION_LINKS, "LINKS: no more than there are");
    check_read(links, count * sizeof(*links));
    any_bytes(&preset->bytes[EXP_START], MIDI_SWITCH_START - EXP_START);
}
void drop_links_check(gp100_preset_record_t *preset, size_t index, uint8_t id, uint8_t parameter)
{
    (void)index; (void)id; (void)parameter;
    any_bytes(&preset->bytes[EXP_START], MIDI_SWITCH_START - EXP_START);
}
bool update_check(gp100_preset_record_t *preset, const gp100_patch_block_t *block)
{
    check_read(block, sizeof(*block));
    any_bytes(&preset->bytes[PACKED_START], MIDI_SWITCH_START - PACKED_START);
    return nondet_bool();
}
bool switch_remove_check(gp100_preset_record_t *preset, uint8_t block_id, uint8_t parameter)
{
    (void)block_id; (void)parameter;
    any_bytes(preset, sizeof(*preset));
    return nondet_bool();
}
void proof_walk(void)
{
    const gp100_preset_record_t *preset = any_record();
    const size_t at = packed_at_id(preset, nondet_u8()), end = packed_at_position(preset, gp100_patch_count(preset));
    if (at != 0u && end != 0u) { REACHED(); CHECK(packed_length(preset, at) != 0u && at + packed_length(preset, at) <= end, "BLOCK before the chain's end"); }
}
void proof_write_block(void)
{
    gp100_preset_record_t *preset = any_record();
    gp100_patch_block_t block;
    ASSUME(is_packed(preset) || block.id < GP100_PATCH_V1_BLOCKS);
    if (write_block(preset, &block, nondet_u32())) REACHED();
}
void proof_pack(void)
{
    gp100_preset_record_t *preset = any_record();
    ASSUME(gp100_patch_count(preset) <= GP100_PATCH_V1_BLOCKS);       /* gp100_patch_insert: longer ones of version 1 are refused before */
    if (pack_chain(preset)) REACHED();
}
#define ANY(name, ...) void proof_any_##name(void) { gp100_preset_record_t *preset = any_record(); __VA_ARGS__; REACHED(); }
ANY(update, gp100_patch_block_t block; gp100_patch_update(preset, &block))
ANY(turn, gp100_patch_block_t block; gp100_patch_turn(preset, &block))
ANY(replace, gp100_patch_replace(preset, nondet_size(), any_family(), nondet_size()))
ANY(expression_set, gp100_patch_expression_t link; gp100_patch_expression_set_at(preset, nondet_size(), nondet_bool() ? &link : NULL))
ANY(expression_clear, gp100_patch_expression_clear_block(preset, nondet_u8()); gp100_patch_expression_set(preset, NULL))
ANY(expression_mode, gp100_patch_expression_set_mode(preset, (gp100_expression_pedal_target_t)nondet_u32()))
ANY(switch_set, gp100_patch_knob_switch_set(preset, nondet_u8(), nondet_u8(), nondet_u8(), nondet_float()))
ANY(switch_remove, gp100_patch_knob_switch_remove(preset, nondet_u8(), nondet_u8()))
ANY(switch_state, gp100_patch_knob_switch_set_state(preset, nondet_u32()))
ANY(footswitch, gp100_patch_toggle_footswitch(preset, nondet_size()))
ANY(midi_apply, gp100_patch_apply_midi_switch(preset, nondet_u32(), nondet_bool()))
/* Not the packed layout; a broken or unknown version counts as the plain one. */
ANY(insert_plain, gp100_patch_insert(preset, nondet_size(), any_family(), nondet_size()))
ANY(remove_plain, gp100_patch_remove(preset, nondet_size()))
ANY(move_plain, gp100_patch_move(preset, nondet_size(), nondet_size()))
ANY(validate, gp100_patch_validate(preset); gp100_patch_validate_stored(preset))
#endif

/* ------------------------------------------------------------------------------------------------ preset_record.c: fields by number or length */
#if defined(GROUP_record) || defined(GROUP_runtime) || defined(GROUP_recall)
int gp100_effect_parameter_index_for_storage_slot(gp100_effect_family_t family, size_t algorithm, uint8_t slot)
{
    (void)slot;
    const int index = nondet_int();
    ASSUME(index >= -1 && index < (int)gp100_effect_parameter_count(family, algorithm));
    return index;
}
bool gp100_effect_apply_parameter_change(gp100_effect_family_t family, size_t algorithm, size_t parameter, float value,
                                         float stored[GP100_PARAMETERS_PER_FAMILY], uint16_t *changes)
{
    (void)value;
    any_bytes(stored, GP100_PARAMETERS_PER_FAMILY * sizeof(float));
    if (changes != NULL) { *changes = nondet_u16(); ASSUME(*changes < 1u << GP100_PARAMETERS_PER_FAMILY); }
    return parameter < gp100_effect_parameter_count(family, algorithm) && nondet_bool();
}
#include "storage/preset_record.c"
#endif
#ifdef GROUP_record
static gp100_effect_family_t any_family(void) { return (gp100_effect_family_t)nondet_u32(); }
void proof_texts(void)
{
    gp100_preset_record_t *preset = any_record();
    const size_t length = nondet_size(), from = nondet_size();
    ASSUME(length <= 60u && from <= 20u);
    gp100_preset_name(preset, fresh(GP100_PRESET_NAME_SIZE + 1u));
    gp100_preset_author(preset, fresh(GP100_PRESET_AUTHOR_SIZE + 1u));
    gp100_preset_notes(preset, fresh(GP100_PRESET_NOTES_SIZE + 1u));
    (void)gp100_preset_update_author(preset, fresh(length), length);
    (void)gp100_preset_update_notes(preset, fresh(length), length);
    char *name = fresh(from + 1u);
    name[from] = '\0';
    if (gp100_preset_set_name(preset, name)) REACHED();
}
void proof_families(void)
{
    gp100_preset_record_t *preset = any_record();
    uint16_t positions[GP100_EFFECT_FAMILY_COUNT];
    gp100_effect_family_t family;
    size_t position;
    uint32_t id;
    float value;
    bool on;
    if (gp100_preset_effect_position(preset, any_family(), &position)) CHECK(position < GP100_EFFECT_FAMILY_COUNT, "POSITION exists");
    if (gp100_preset_effect_at_position(preset, nondet_size(), &family)) { REACHED(); CHECK((unsigned)family < GP100_EFFECT_FAMILY_COUNT, "FAMILY exists"); }
    (void)gp100_preset_algorithm_id(preset, any_family(), &id);
    (void)gp100_preset_parameter(preset, any_family(), nondet_size(), &value);
    (void)gp100_preset_effect_enabled(preset, any_family(), &on);
    (void)gp100_preset_set_effect_enabled(preset, any_family(), on);
    (void)gp100_preset_set_effect_positions(preset, positions);
}
void proof_select(void) { if (gp100_preset_select_algorithm(any_record(), any_family(), nondet_size())) REACHED(); }
void proof_knob(void)
{
    uint16_t slots;
    if (gp100_preset_set_parameter(any_record(), any_family(), nondet_size(), nondet_float(), &slots)) REACHED();
}
void proof_controls(void)
{
    gp100_preset_record_t *preset = any_record();
    gp100_control_target_t target;
    uint16_t family;
    uint32_t address;
    float low, high;
    if (gp100_preset_control_target(preset, nondet_size(), &target)) { REACHED(); CHECK(!target.assigned || (unsigned)target.family < GP100_EFFECT_FAMILY_COUNT, "FAMILY exists"); }
    __CPROVER_havoc_object(&target);
    target.assigned = nondet_bool();
    (void)gp100_preset_set_control_target(preset, nondet_size(), &target);
    if (gp100_preset_control_assignment(preset, nondet_size(), nondet_size(), &family)) CHECK(family < GP100_EFFECT_FAMILY_COUNT || family == UINT16_MAX, "FAMILY exists");
    (void)gp100_preset_set_control_assignment(preset, nondet_size(), nondet_size(), nondet_u16());
    (void)gp100_preset_control_range(preset, (gp100_control_range_t)nondet_u32(), &low, &high);
    (void)gp100_preset_set_control_range(preset, (gp100_control_range_t)nondet_u32(), nondet_float(), nondet_float());
    (void)gp100_preset_flash_address(nondet_u16(), &address);
}
void proof_crc(void) { const size_t size = nondet_size(); ASSUME(size <= 64u); (void)gp100_crc32(fresh(size), size); REACHED(); }
void proof_checksum(void)
{
    gp100_preset_record_t *preset = any_record();
    gp100_preset_update_crc(preset);
    const gp100_preset_validation_t result = gp100_preset_validate(preset);
    REACHED();
    CHECK(result == GP100_PRESET_VALID || result == GP100_PRESET_ERASED, "CHECKSUM fits the record it was made for");
}
#endif

/* ------------------------------------------------------------------------------------------------ preset_normalize.c: a Valeton preset is repaired */
#ifdef GROUP_normalize
#include "storage/preset_normalize.c"
static bool any_valid(void *context, gp100_effect_family_t family, uint32_t id)
{
    (void)context; (void)id;
    CHECK((unsigned)family < GP100_EFFECT_FAMILY_COUNT, "FAMILY exists");
    return nondet_bool();
}
static uint32_t any_default(void *context, gp100_effect_family_t family) { (void)context; (void)family; return nondet_u32(); }
static size_t any_count(void *context, gp100_effect_family_t family, uint32_t id)
{
    (void)context; (void)id;
    CHECK((unsigned)family < GP100_EFFECT_FAMILY_COUNT, "FAMILY exists");
    const size_t count = nondet_size();
    ASSUME(count <= (family == GP100_EFFECT_CABINET ? 2u : 1u));       /* up to 10 knobs, all handled alike */
    return count;
}
static bool any_rule(void *context, gp100_effect_family_t family, uint32_t id, size_t parameter,
                     const float stored[GP100_PARAMETERS_PER_FAMILY], gp100_parameter_rule_t *rule)
{
    (void)context; (void)family; (void)id; (void)parameter;
    check_read(stored, GP100_PARAMETERS_PER_FAMILY * sizeof(float));
    gp100_parameter_rule_t any;
    *rule = any;
    return nondet_bool();
}
static gp100_effect_catalog_t any_catalog(void)
{
    gp100_effect_catalog_t catalog;
    catalog.algorithm_is_valid = nondet_bool() ? any_valid : NULL;
    catalog.default_algorithm = nondet_bool() ? any_default : NULL;
    catalog.parameter_count = nondet_bool() ? any_count : NULL;
    catalog.parameter_rule = nondet_bool() ? any_rule : NULL;
    return catalog;
}
uint32_t algorithms_check(gp100_preset_record_t *record, const gp100_effect_catalog_t *catalog)
{
    (void)catalog;
    any_bytes(&record->bytes[PRESET_ALGORITHM_OFFSET], PRESET_ENABLE_OFFSET - PRESET_ALGORITHM_OFFSET);
    return nondet_u32();
}
void proof_algorithms(void)
{
    const gp100_effect_catalog_t catalog = any_catalog();
    (void)normalize_algorithms(any_record(), &catalog);
    REACHED();
}
void proof_normalize(void)
{
    gp100_preset_record_t *preset = any_record();
    const gp100_effect_catalog_t catalog = any_catalog();
    bool seen[GP100_EFFECT_FAMILY_COUNT] = {false};
    (void)gp100_preset_normalize(preset, nondet_bool() ? &catalog : NULL);
    REACHED();
    for (size_t i = 0u; i < GP100_EFFECT_FAMILY_COUNT; ++i)
    {
        const uint16_t family = read_u16_le(&preset->bytes[PRESET_CHAIN_OFFSET + 2u * i]);
        CHECK(family < GP100_EFFECT_FAMILY_COUNT && !seen[family], "ORDER: every effect once");
        ASSUME(family < GP100_EFFECT_FAMILY_COUNT);
        seen[family] = true;
        CHECK(read_u16_le(&preset->bytes[PRESET_ENABLE_OFFSET + 2u * i]) <= 1u, "ON or off");
    }
}
/* One family, one knob with a range: what is there afterwards lies in it. Except NaN: the repair lets that through (README, "Found"). */
static bool one_rule(void *context, gp100_effect_family_t family, uint32_t id, size_t parameter,
                     const float stored[GP100_PARAMETERS_PER_FAMILY], gp100_parameter_rule_t *rule)
{
    (void)context; (void)family; (void)id; (void)stored;
    *rule = (gp100_parameter_rule_t){.storage_slot = (uint8_t)parameter, .minimum = 0.0f, .maximum = 99.0f, .default_value = 50.0f};
    return true;
}
static size_t one_count(void *context, gp100_effect_family_t family, uint32_t id) { (void)context; (void)id; return family == GP100_EFFECT_PRE_FX ? 1u : 0u; }
void proof_range(void)
{
    gp100_preset_record_t *preset = any_record();
    const gp100_effect_catalog_t catalog = {.algorithm_is_valid = any_valid, .default_algorithm = any_default, .parameter_count = one_count, .parameter_rule = one_rule};
    (void)normalize_algorithms(preset, &catalog);
    const float value = read_float_le(&preset->bytes[PRESET_PARAMETER_OFFSET]);
    REACHED();
    CHECK(isnan(value) || (value >= 0.0f && value <= 99.0f), "KNOB in its range, or not a number");
}
#endif

/* ------------------------------------------------------------------------------------------------ preset_order.c: the order and the scenes */
#ifdef GROUP_order
#include "storage/preset_order.h"
#include "storage/flash_commit.h"
/* What is in the flash can be anything, with a correct checksum. */
bool gp100_flash_commit_read(const uint8_t *slot, size_t size, uint32_t tag, uint32_t *generation)
{
    (void)tag;
    check_read(slot, size);
    *generation = nondet_u32();
    return nondet_bool();
}
bool gp100_flash_commit_write(const gp100_flash_update_hooks_t *hooks, uint32_t address, const uint8_t *payload, size_t size, uint32_t tag, uint32_t generation)
{
    (void)hooks; (void)tag; (void)generation;
    check_read(payload, size);
    CHECK(address >= GP100_PRESET_ORDER_BASE && address + size <= GP100_PRESET_ORDER_BASE + GP100_PRESET_ORDER_BYTES, "FLASH: in the order's place");
    return nondet_bool();
}
bool gp100_flash_bytes_are_erased(const uint8_t *bytes, size_t size) { check_read(bytes, size); return nondet_bool(); }
#include "storage/preset_order.c"
static bool hook_read(void *context, uint32_t address, uint8_t *to, size_t size) { (void)context; (void)address; (void)to; (void)size; return nondet_bool(); }
static bool hook_erase(void *context, uint32_t address)
{
    (void)context;
    CHECK(address == GP100_PRESET_ORDER_BASE || address == GP100_PRESET_ORDER_BASE + GP100_FLASH_SECTOR_SIZE, "FLASH: in the order's place");
    return nondet_bool();
}
static bool hook_program(void *context, uint32_t address, const uint8_t *from, size_t size) { (void)context; (void)address; (void)from; (void)size; return nondet_bool(); }

/* Every preset once, and only scenes that exist. */
static bool order_ok(const gp100_preset_order_t *order)
{
    uint32_t seen = 0u;
    for (size_t i = 0u; i < GP100_USER_PRESETS; ++i)
    {
        if (order->slots[i] >= GP100_USER_PRESETS || (seen >> order->slots[i] & 1u) != 0u) return false;
        seen |= 1u << order->slots[i];
        if (order->scenes[i][0] > GP100_USER_PRESETS || order->scenes[i][1] > GP100_USER_PRESETS) return false;
    }
    return true;
}
static gp100_preset_order_t *any_order(void) { gp100_preset_order_t *order = fresh(sizeof(*order)); ASSUME(order_ok(order)); return order; }
static bool song_ok(const uint8_t *song, uint16_t count)
{
    if (count < 1u || count > GP100_SONG_SCENES) return false;
    for (uint16_t i = 0u; i < GP100_SONG_SCENES; ++i) if (i < count && song[i] >= GP100_USER_PRESETS) return false;
    return true;
}
void proof_load(void)
{
    gp100_preset_order_t *order = fresh(sizeof(*order));
    gp100_preset_order_load(nondet_bool() ? fresh(GP100_PRESET_ORDER_BYTES) : NULL, order);
    REACHED();
    CHECK(order_ok(order), "ORDER: every preset once, only scenes that exist");
}
void proof_song(void)
{
    const gp100_preset_order_t *order = any_order();
    const uint16_t position = nondet_u16();
    uint8_t *song = fresh(GP100_SONG_SCENES);
    ASSUME(position < GP100_USER_PRESETS);
    const uint16_t count = gp100_preset_order_song(order, position, nondet_u16(), song);
    REACHED();
    CHECK(song_ok(song, count), "SONG of presets that exist");
}
void proof_songs(void)
{
    const gp100_preset_order_t *order = any_order();
    const uint16_t room = nondet_u16();
    ASSUME(room <= GP100_USER_PRESETS + 1u);
    CHECK(gp100_preset_order_songs(order, nondet_u16(), fresh(room * GP100_SONG_SCENES), room) <= GP100_USER_PRESETS, "SONGS: no more than presets");
    REACHED();
}
uint16_t song_check(const gp100_preset_order_t *order, uint16_t position, uint16_t home, uint8_t positions[GP100_SONG_SCENES])
{
    (void)home;
    check_read(order, sizeof(*order));
    CHECK(position < GP100_USER_PRESETS, "POSITION exists");
    any_bytes(positions, GP100_SONG_SCENES);
    return nondet_u16();
}
void proof_set_song(void)
{
    gp100_preset_order_t *order = any_order();
    if (gp100_preset_order_set_song(order, fresh(GP100_SONG_SCENES))) REACHED();
    CHECK(order_ok(order), "ORDER: every preset once, only scenes that exist");
}
void proof_move_preset(void)
{
    gp100_preset_order_t *order = any_order();
    if (gp100_preset_order_move(order, nondet_u16(), nondet_u16())) REACHED();
    CHECK(order_ok(order), "ORDER: every preset once, only scenes that exist");
    CHECK(gp100_preset_order_position(order, nondet_u16()) <= GP100_USER_PRESETS, "POSITION exists");
}
void proof_save(void)
{
    const gp100_flash_update_hooks_t hooks = {.read = hook_read, .erase_sector = hook_erase, .program_page = hook_program};
    if (gp100_preset_order_save(fresh(GP100_PRESET_ORDER_BYTES), &hooks, fresh(sizeof(gp100_preset_order_t)))) REACHED();
}
#endif

/* ------------------------------------------------------------------------------------------------ the catalog: the contracts used above */
#ifdef GROUP_rules
#include "audio/effects/builder/fx_slots.c"
/* A recipe that gp100_fxb_parse accepted has at most ten knobs with sensible ranges (messages.py; control_ok in fx_builder.c). */
static gp100_fx_slot_info_t a_slot;
const gp100_fx_slot_info_t *slot_check(unsigned slot) { CHECK(slot < GP100_FX_SLOT_COUNT, "SLOT exists"); return &a_slot; }
static void any_slots(void)
{
    __CPROVER_havoc_object(&a_slot);
    ASSUME(a_slot.control_count <= GP100_FXB_MAX_CONTROLS);
    for (size_t k = 0u; k < GP100_FXB_MAX_CONTROLS; ++k)
    {
        const gp100_fxb_control_t *c = &a_slot.control[k];
        ASSUME(isfinite(c->min) && isfinite(c->max) && c->min < c->max && c->def >= c->min && c->def <= c->max);
    }
}
#define refresh catalog_refresh
#include "audio/effects/effect_catalog.c"
#undef ARRAY_COUNT
#include "audio/effects/effect_parameter_rules.c"
static bool exists(gp100_effect_family_t family, size_t algorithm)
{
    return (unsigned)family < 9u && algorithm < 64u && algorithm < families[family].algorithm_count + gp100_extra_count(family);
}
/* The app can leave any effect out of the firmware. left_in: whether the one that a case is about is there. */
static bool left_in;
bool available_check(gp100_effect_family_t family, size_t algorithm) { return exists(family, algorithm) && left_in; }
bool any_available_check(gp100_effect_family_t family, size_t algorithm) { return exists(family, algorithm) && nondet_bool(); }
void proof_available(void)
{
    const unsigned family = nondet_u32();
    const size_t algorithm = nondet_size();
    __CPROVER_havoc_object((void *)gp100_effect_installed);
    if (gp100_effect_available((gp100_effect_family_t)family, algorithm)) {
        REACHED();
        CHECK(exists((gp100_effect_family_t)family, algorithm), "EFFECT exists");
    }
}
/* Every family on its own, with any effect number. The last one stands for the families that do not exist. */
static void each_effect(void (*check)(gp100_effect_family_t family, size_t algorithm))
{
    const unsigned family = nondet_u32();
    const size_t algorithm = nondet_size();
    left_in = nondet_bool();
    for (unsigned f = 0u; f < 9u; ++f) if (family == f) { check((gp100_effect_family_t)f, algorithm); ASSUME(false); }
    check((gp100_effect_family_t)family, algorithm);
}
void proof_index(void)
{
    const unsigned family = nondet_u32();
    const uint32_t id = nondet_u32();
    for (unsigned f = 0u; f < 10u; ++f) if (family == f || (f == 9u && family > f)) {
        const gp100_effect_family_t which = (gp100_effect_family_t)(f < 9u ? f : family);
        const int index = gp100_effect_algorithm_index(which, id);
        REACHED();
        CHECK(index == -1 || (f < 9u && index >= 0 && index < 64), "ALGORITHM exists");
        ASSUME(false);
    }
}
/* No id twice in a family, so gp100_effect_algorithm_index() leads back to the effect it came from. */
void proof_id(void)
{
    const gp100_effect_family_t family = (gp100_effect_family_t)nondet_u32();
    const size_t one = nondet_size(), other = nondet_size();
    uint32_t id, other_id;
    left_in = true;
    if (one != other && gp100_effect_algorithm_id(family, one, &id) && gp100_effect_algorithm_id(family, other, &other_id)) {
        REACHED();
        CHECK(id != other_id, "ID of one effect only");
    }
}
static void check_count(gp100_effect_family_t family, size_t algorithm)
{
    uint8_t slot;
    const size_t count = gp100_effect_parameter_count(family, algorithm), parameter = nondet_size();
    CHECK(count <= GP100_EFFECT_MAX_PARAMETERS && (count == 0u || ((unsigned)family < GP100_EFFECT_FAMILY_COUNT && algorithm < 64u)), "KNOBS: at most ten");
    CHECK(family != GP100_EFFECT_CABINET || count == 0u || count == GP100_CABINET_PARAMETER_COUNT, "KNOBS of a cabinet");
    if (gp100_effect_parameter_storage_slot(family, algorithm, parameter, &slot)) {
        REACHED();
        CHECK(parameter < count && slot < GP100_PARAMETERS_PER_FAMILY && (family != GP100_EFFECT_CABINET || slot == parameter + 1u), "SLOT exists");
    }
    const int index = gp100_effect_parameter_index_for_storage_slot(family, algorithm, nondet_u8());
    CHECK(index == -1 || (index >= 0 && (size_t)index < count), "KNOB exists");
}
static void check_sync(gp100_effect_family_t family, size_t algorithm)
{
    CHECK(gp100_effect_tempo_sync_selector_slots(family, algorithm) < 1u << GP100_PARAMETERS_PER_FAMILY, "SLOTS that exist");
    REACHED();
    (void)gp100_effect_algorithm_name(family, algorithm);
    (void)gp100_effect_algorithm_short_name(family, algorithm);
    (void)gp100_effect_algorithm_is_user_slot(family, algorithm);
}
static float stored[GP100_PARAMETERS_PER_FAMILY];
static void check_rule(gp100_effect_family_t family, size_t algorithm)
{
    gp100_parameter_rule_t rule;
    const size_t parameter = nondet_size();
    if (gp100_effect_parameter_rule(family, algorithm, parameter, nondet_bool() ? stored : NULL, &rule)) {
        REACHED();
        CHECK(rule.storage_slot < GP100_PARAMETERS_PER_FAMILY && isfinite(rule.minimum) && isfinite(rule.maximum) &&
              rule.default_value >= rule.minimum && rule.default_value <= rule.maximum, "RULE: a slot that exists, a default in the range");
    }
}
bool rule_check(gp100_effect_family_t family, size_t algorithm, size_t parameter, const float values[GP100_PARAMETERS_PER_FAMILY], gp100_parameter_rule_t *rule)
{
    (void)family; (void)algorithm; (void)parameter;
    gp100_parameter_rule_t any;
    check_read(values, sizeof(stored));
    ASSUME(any.storage_slot < GP100_PARAMETERS_PER_FAMILY);
    *rule = any;
    return nondet_bool();
}
int selector_check(gp100_effect_family_t family, size_t algorithm, size_t parameter) { (void)family; (void)algorithm; (void)parameter; return nondet_int(); }
static void check_apply(gp100_effect_family_t family, size_t algorithm)
{
    uint16_t slots;
    const size_t parameter = nondet_size();
    if (gp100_effect_apply_parameter_change(family, algorithm, parameter, nondet_float(), stored, &slots)) {
        REACHED();
        CHECK(slots < 1u << GP100_PARAMETERS_PER_FAMILY, "SLOTS that exist");
    }
}
void proof_count(void) { any_slots(); each_effect(check_count); }
void proof_sync(void) { any_slots(); each_effect(check_sync); }
void proof_rule(void) { any_slots(); __CPROVER_havoc_object(stored); each_effect(check_rule); }
void proof_apply(void) { any_slots(); __CPROVER_havoc_object(stored); each_effect(check_apply); }
void proof_default(void) { (void)gp100_effect_default_algorithm_id((gp100_effect_family_t)nondet_u32()); REACHED(); }
void proof_beats(void) { (void)gp100_effect_tempo_beats(nondet_size()); (void)gp100_effect_tempo_beats_for_rate(nondet_float()); REACHED(); }
#endif

/* ------------------------------------------------------------------------------------------------ what uses a loaded preset right away */
#if defined(GROUP_runtime) || defined(GROUP_recall)
#include "storage/patch_chain.h"
/* As GROUP_chain proves them, for a record with any content. */
bool gp100_patch_is_native(const gp100_preset_record_t *preset) { return preset != NULL && preset->bytes[0x308] == 'O' && preset->bytes[0x309] == 'G'; }
size_t gp100_patch_count(const gp100_preset_record_t *preset) { return gp100_patch_is_native(preset) ? preset->bytes[0xf] : 0u; }
static bool a_block(const gp100_patch_block_t *block)
{
    if (block->id >= GP100_PATCH_MAX_BLOCKS || block->footswitches > GP100_PATCH_FOOTSWITCH_EXP) return false;
    return block->algorithm == GP100_PATCH_UNKNOWN_ALGORITHM ? (unsigned)block->family < 255u
                                                             : (unsigned)block->family < GP100_EFFECT_FAMILY_COUNT && block->algorithm < 64u;
}
bool gp100_patch_block_at(const gp100_preset_record_t *preset, size_t position, gp100_patch_block_t *block)
{
    gp100_patch_block_t any;
    check_record(preset);
    if (position >= GP100_PATCH_MAX_BLOCKS || position >= gp100_patch_count(preset) || nondet_bool()) return false;
    ASSUME(a_block(&any));
    *block = any;
    return true;
}
bool gp100_patch_update(gp100_preset_record_t *preset, const gp100_patch_block_t *block)
{
    check_read(block, sizeof(*block));
    any_bytes(preset, sizeof(*preset));
    return nondet_bool();
}
#endif
#ifdef GROUP_runtime
bool gp100_settings_get_i16(const gp100_settings_record_t *settings, gp100_settings_field_t field, int16_t *value)
{
    (void)settings; (void)field;
    *value = (int16_t)nondet_u16();
    return nondet_bool();
}
size_t gp100_effect_algorithm_count(gp100_effect_family_t family) { const size_t count = nondet_size(); ASSUME(count <= 64u); return (unsigned)family < GP100_EFFECT_FAMILY_COUNT ? count : 0u; }
#include "audio/effects/effect_runtime.c"
#include "audio/effects/effect_chain.c"
static gp100_effect_runtime_t the_runtime;
static gp100_effect_runtime_t *any_runtime(void) { __CPROVER_havoc_object(&the_runtime); return &the_runtime; }
static uint32_t *nine_actions(void) { return fresh(GP100_EFFECT_FAMILY_COUNT * sizeof(uint32_t)); }
void proof_native(void)
{
    if (load_native_patch(any_runtime(), any_record(), nine_actions())) REACHED();
}
void proof_apply_stock(void) { if (apply_preset_stock(any_runtime(), any_record(), nine_actions())) REACHED(); }
void proof_sync_stock(void) { if (sync_preset_stock(any_runtime(), any_record(), nine_actions())) REACHED(); }
bool chain_ready(const gp100_effect_chain_t *chain)
{
    if (chain->native && chain->count > GP100_PATCH_MAX_BLOCKS) return false;
    for (size_t i = 0u; i < (chain->native ? GP100_PATCH_MAX_BLOCKS : GP100_EFFECT_FAMILY_COUNT); ++i)
        if (i < chain_count(chain) && ((unsigned)chain->family_at_position[i] >= GP100_EFFECT_FAMILY_COUNT || slot_at(chain, i) >= GP100_PATCH_MAX_BLOCKS)) return false;
    return true;
}
void proof_effect_chain(void)
{
    gp100_effect_chain_t *chain = fresh(sizeof(*chain));
    if (gp100_effect_chain_from_preset(chain, any_record())) { REACHED(); CHECK(chain_ready(chain), "CHAIN: only effects and slots that exist"); }
}
static void one_effect(void *context, gp100_effect_family_t family, const gp100_effect_slot_state_t *slot, float *audio, size_t frames)
{
    (void)context;
    REACHED();
    check_read(slot, sizeof(*slot));
    CHECK((unsigned)family < GP100_EFFECT_FAMILY_COUNT, "FAMILY exists");
    any_bytes(audio, frames * 2u * sizeof(float));
}
/* Whatever is in the chain's own memory. */
void proof_process(void)
{
    static gp100_effect_chain_t chain;
    static float audio[128], scratch[64];
    const gp100_effect_chain_ops_t ops = {.process_effect = one_effect};
    __CPROVER_havoc_object(&chain);
    (void)gp100_effect_chain_process_block(&chain, any_runtime(), nondet_u16(), audio, 64u, &ops);
}
void proof_enable(void)
{
    uint32_t action;
    if (gp100_effect_runtime_set_enabled(any_runtime(), (gp100_effect_family_t)nondet_u32(), nondet_bool(), &action)) REACHED();
}
void proof_choose(void)
{
    uint32_t action;
    if (gp100_effect_runtime_select_algorithm(any_runtime(), (gp100_effect_family_t)nondet_u32(), nondet_size(), &action)) REACHED();
}
void proof_target(void)
{
    uint16_t slots;
    if (gp100_effect_runtime_set_control_target(any_runtime(), any_record(), nondet_size(), nondet_float(), &slots) == GP100_CONTROL_UPDATE_APPLIED) REACHED();
}
bool yes_check(const gp100_preset_record_t *preset) { check_record(preset); return true; }
bool no_check(const gp100_preset_record_t *preset) { check_record(preset); return false; }
static void tap(void)
{
    static gp100_settings_record_t settings;
    gp100_preset_record_t *preset = any_record();
    (void)gp100_effect_runtime_tap_sync_algorithm_changed(preset, any_record());
    if (gp100_effect_runtime_apply_tap_sync(preset, &settings, nondet_bool() ? any_runtime() : NULL, fresh(GP100_EFFECT_FAMILY_COUNT * sizeof(uint16_t)))) REACHED();
}
void proof_tap(void) { tap(); }
void proof_tap_stock(void) { tap(); }
#endif

/* ------------------------------------------------------------------------------------------------ a stored preset becomes the current one */
#ifdef GROUP_recall
#include "app/preset_runtime.c"
#include "protocol/midi/sysex/vendor_sysex_live.c"
uint32_t gp100_preset_normalize(gp100_preset_record_t *record, const gp100_effect_catalog_t *catalog) { (void)catalog; any_bytes(record, sizeof(*record)); return nondet_u32(); }
bool gp100_patch_validate_stored(const gp100_preset_record_t *preset) { check_record(preset); return nondet_bool(); }
bool gp100_effect_chain_from_preset(gp100_effect_chain_t *chain, const gp100_preset_record_t *preset)
{
    check_record(preset);
    any_bytes(chain, sizeof(*chain));
    return nondet_bool();
}
static bool effects_loaded(gp100_effect_runtime_t *runtime, const gp100_preset_record_t *preset, uint32_t *actions)
{
    check_record(preset);
    any_bytes(runtime, sizeof(*runtime));
    any_bytes(actions, GP100_EFFECT_FAMILY_COUNT * sizeof(*actions));
    return nondet_bool();
}
bool gp100_effect_runtime_apply_preset(gp100_effect_runtime_t *runtime, const gp100_preset_record_t *preset, uint32_t actions[GP100_EFFECT_FAMILY_COUNT])
{ return effects_loaded(runtime, preset, actions); }
bool gp100_effect_runtime_sync_preset(gp100_effect_runtime_t *runtime, const gp100_preset_record_t *preset, uint32_t actions[GP100_EFFECT_FAMILY_COUNT])
{ return effects_loaded(runtime, preset, actions); }
bool gp100_effect_runtime_apply_tap_sync(gp100_preset_record_t *preset, const gp100_settings_record_t *settings, gp100_effect_runtime_t *runtime,
                                         uint16_t selectors[GP100_EFFECT_FAMILY_COUNT])
{
    (void)runtime;
    check_read(settings, sizeof(*settings));
    any_bytes(preset, sizeof(*preset));
    any_bytes(selectors, GP100_EFFECT_FAMILY_COUNT * sizeof(*selectors));
    return nondet_bool();
}
bool gp100_audio_output_level_set_target(gp100_audio_output_level_t *level, uint8_t percent) { (void)percent; any_bytes(level, sizeof(*level)); return nondet_bool(); }
bool gp100_firmware_runtime_set_volume_pedal(gp100_firmware_runtime_t *runtime, float percent, gp100_volume_pedal_position_t position)
{
    (void)percent;
    runtime->volume_pedal_percent = nondet_u8();
    runtime->volume_pedal_position = position;
    return nondet_bool();
}
bool gp100_looper_set_tempo(gp100_looper_engine_t *looper, uint32_t rate, uint16_t bpm) { (void)rate; (void)bpm; check_read(looper, sizeof(*looper)); return nondet_bool(); }
bool gp100_settings_set_i16(gp100_settings_record_t *settings, gp100_settings_field_t field, int16_t value) { (void)field; (void)value; any_bytes(settings, sizeof(*settings)); return nondet_bool(); }
bool gp100_sysex_build_preset_descriptor(uint32_t address, uint16_t preset, uint8_t *response, size_t capacity, size_t *length)
{
    (void)address;
    CHECK(preset < GP100_TOTAL_LOGICAL_PRESETS, "PRESET exists");
    any_bytes(response, capacity);
    *length = nondet_size();
    return nondet_bool();
}
bool gp100_sysex_encode_preset_transfer(const gp100_preset_record_t *preset, uint16_t position, uint8_t *to, size_t capacity, size_t *length)
{
    (void)position;
    check_record(preset);
    any_bytes(to, capacity);
    *length = nondet_size();
    ASSUME(*length <= capacity);
    return nondet_bool();
}
bool gp100_sysex_transfer_init(gp100_sysex_transfer_t *transfer, const uint8_t *data, size_t length) { check_read(data, length); any_bytes(transfer, sizeof(*transfer)); return nondet_bool(); }
bool gp100_sysex_nibble_decode(const uint8_t *from, size_t size, uint8_t *raw, size_t capacity, size_t *length)
{
    *length = size / 2u;
    if (size % 2u != 0u || size / 2u > capacity) return false;
    check_read(from, size);
    any_bytes(raw, size / 2u);
    return true;
}
bool gp100_og_edit_build_names(uint32_t address, uint8_t from, uint8_t count, const char names[][GP100_OG_EDIT_NAME_BYTES], uint8_t *response, size_t capacity, size_t *length)
{
    (void)address; (void)from; (void)length;
    check_read(names, (size_t)count * GP100_OG_EDIT_NAME_BYTES);
    any_bytes(response, capacity);
    return nondet_bool();
}
static bool any_loader(void *context, uint16_t position, gp100_preset_record_t *preset)
{
    (void)context;
    CHECK(position < GP100_USER_PRESETS, "PRESET exists");
    any_bytes(preset, sizeof(*preset));
    return nondet_bool();
}
void stamp_check(gp100_preset_record_t *record) { any_bytes(&record->bytes[GP100_PRESET_CRC_OFFSET], 4u); }
gp100_preset_validation_t crc_fits_check(const gp100_preset_record_t *record) { check_record(record); return nondet_bool() ? GP100_PRESET_VALID : GP100_PRESET_BAD_CRC; }
static gp100_firmware_runtime_t the_pedal;
static gp100_sysex_live_session_t the_session;
static gp100_sysex_live_hooks_t some_hooks(void)
{
    return (gp100_sysex_live_hooks_t){.load_preset = any_loader, .session = nondet_bool() ? &the_session : NULL,
                                      .load_stored_preset = nondet_bool() ? any_loader : NULL, .load_factory_preset = nondet_bool() ? any_loader : NULL};
}
static gp100_sysex_view_t any_request(size_t longest)
{
    gp100_sysex_view_t view;
    view.address = nondet_u32();
    view.payload_length = nondet_size();
    ASSUME(view.payload_length <= longest);
    view.payload = fresh(view.payload_length);
    return view;
}
/* The pedal's state is any as far as these functions look at it. */
static void any_pedal(void)
{
    any_bytes(&the_pedal.preset, sizeof(the_pedal.preset));
    the_pedal.ui.logical_preset = nondet_u16();
    the_pedal.ui.tap_tempo_enabled = nondet_bool();
    the_pedal.volume_pedal_percent = nondet_u8();
    the_session.selected_logical_preset = nondet_u16();
    the_session.selected_logical_preset_valid = nondet_bool();
    ASSUME(the_pedal.ui.logical_preset < GP100_TOTAL_LOGICAL_PRESETS && the_session.selected_logical_preset < GP100_TOTAL_LOGICAL_PRESETS);
}
void proof_load(void)
{
    gp100_preset_recall_result_t result;
    any_pedal();
    if (gp100_preset_runtime_load_and_recall(nondet_u16(), any_loader, NULL, &the_pedal.catalog, &the_pedal.settings, &the_pedal.preset, &the_pedal.ui, &the_pedal.chain,
                                             &the_pedal.effects, &the_pedal.output, &result)) {
        REACHED();
        CHECK(the_pedal.ui.logical_preset < GP100_TOTAL_LOGICAL_PRESETS, "PRESET exists");
    }
}
void proof_consumers(void)
{
    gp100_sysex_live_result_t result;
    any_pedal();
    if (rebuild_preset_consumers(&the_pedal, &result)) REACHED();
}
bool recall_check(uint16_t position, gp100_preset_loader_t loader, void *context, const gp100_effect_catalog_t *catalog, const gp100_settings_record_t *settings,
                  gp100_preset_record_t *preset, gp100_ui_runtime_t *ui, gp100_effect_chain_t *chain, gp100_effect_runtime_t *effects,
                  gp100_audio_output_level_t *output, gp100_preset_recall_result_t *result)
{
    (void)position; (void)loader; (void)context; (void)catalog; (void)settings; (void)ui; (void)chain; (void)effects; (void)output; (void)result;
    any_bytes(preset, sizeof(*preset));
    return nondet_bool();
}
void proof_stored(void)
{
    gp100_sysex_live_result_t result;
    const gp100_sysex_live_hooks_t hooks = some_hooks();
    any_pedal();
    if (recall_stored_preset(&the_pedal, &hooks, nondet_u16(), &result)) REACHED();
}
void proof_download(void)
{
    uint8_t response[GP100_SYSEX_FACTORY_MAX_MESSAGE_BYTES];
    size_t length;
    const gp100_sysex_live_hooks_t hooks = some_hooks();
    const gp100_sysex_view_t request = any_request(8u);
    any_pedal();
    if (prepare_preset_download(&request, &the_pedal, &hooks, response, sizeof(response), &length) == GP100_SYSEX_LIVE_RESPONSE) REACHED();
}
void proof_names(void)
{
    uint8_t response[GP100_SYSEX_FACTORY_MAX_MESSAGE_BYTES];
    size_t length;
    const gp100_sysex_live_hooks_t hooks = some_hooks();
    gp100_sysex_view_t request = any_request(8u);
    any_pedal();
    request.address = GP100_OG_EDIT_READ_NAMES;
    if (handle_read(&request, GP100_SYSEX_DOMAIN_OG_EDIT, &the_pedal, &hooks, response, sizeof(response), &length) == GP100_SYSEX_LIVE_RESPONSE) REACHED();
}
void proof_action(void)
{
    gp100_sysex_effect_action_t action;
    if (apply_effect_action(any_record(), &action)) REACHED();
}
#endif

/* ------------------------------------------------------------------------------------------------ OpenGP100's own effects use knobs as table indexes */
#ifdef GROUP_extra
#include "audio/effects/extra/extra_run.c"
static gp100_extra_parameter_t knob[3];
static void check_knobs(const float *knobs)
{
    REACHED();
    for (unsigned i = 0u; i < 3u; ++i) CHECK(knobs[i] >= knob[i].minimum && knobs[i] <= knob[i].maximum, "KNOB in its range");
}
static void any_reset(void *state, const float *knobs) { (void)state; check_knobs(knobs); }
static void any_process(void *state, const float *knobs, float *audio, size_t frames, bool on)
{
    (void)state; (void)on;
    check_knobs(knobs);
    any_bytes(audio, frames * 2u * sizeof(float));
}
float gp100_effect_tempo_beats(size_t selector) { return selector == 0u ? 4.0f : selector == 1u ? 0.25f : 1.0f; }
float tempo_check(const gp100_extra_parameter_t *one, float selector, uint16_t beat_ms)
{
    (void)selector; (void)beat_ms;
    const float value = nondet_float();
    ASSUME(value >= one->minimum && value <= one->maximum);
    return value;
}
static void any_knobs(void)
{
    for (unsigned i = 0u; i < 3u; ++i) {
        knob[i] = (gp100_extra_parameter_t){.name = "Trail", .minimum = nondet_float(), .maximum = nondet_float(), .sync = nondet_u8(), .unit = nondet_u8()};
        ASSUME(isfinite(knob[i].minimum) && isfinite(knob[i].maximum) && knob[i].minimum <= knob[i].maximum && knob[i].sync <= 3u);
    }
}
/* Whatever a preset holds, also NaN: an effect gets only values in the range of its knobs. */
void proof_clamp(void)
{
    static gp100_effect_processor_t processor;
    static float state[16];
    gp100_effect_slot_state_t slot;
    float stored[GP100_PARAMETERS_PER_FAMILY], audio[16];
    any_knobs();
    slot.enabled = nondet_bool();
    processor.modulation = (void *)state;
    processor.modulation_loaded = nondet_bool();
    processor.tempo_period_ms = nondet_u16();
    const gp100_extra_effect_t effect = {.parameter_count = 3u, .parameters = knob, .flags = nondet_u8(), .reset = any_reset, .process = any_process};
    (void)gp100_extra_run(&processor, GP100_EFFECT_MODULATION, &slot, &effect, stored, audio, 8u, nondet_bool(), nondet_bool());
}
#endif
