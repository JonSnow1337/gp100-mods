/* Proof: what the player saved survives a power cut, and the storage code stays inside its own flash.
 *
 * Each group (-DGROUP_x) includes the real source files, unchanged, and a flash with any content. An erase or a write is done whole, or it
 * fails, or the power goes (from then on nothing changes the flash any more). What is not done whole leaves:
 *   a write    any of its bits not written
 *   an erase   any bits already 1, or any bits 0 (the chip may first set everything to 0), or noise
 * Checksums are any function: the same bytes give the same sum, nothing else is known. NO_CHANCE marks the only assumption about them. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

bool nondet_bool(void);
uint8_t nondet_u8(void);
uint16_t nondet_u16(void);
uint32_t nondet_u32(void);
size_t nondet_size(void);
int nondet_int(void);

_Static_assert(sizeof(void *) == 4u && sizeof(size_t) == 4u && sizeof(long) == 4u && (char)-1 > 0, "not the pedal's");
static void *fresh(size_t size) { return __CPROVER_allocate(size, 0); }

#define CHECK __CPROVER_assert
#define ASSUME __CPROVER_assume
/* Torn bytes do not by chance fit to a checksum, and noise does not by chance look like a record. */
#define NO_CHANCE __CPROVER_assume
/* Must fail in every proof (messages.py): a proof of code that never runs proves nothing. */
#define REACHED() CHECK(false, "REACH")

static void check_read(const void *from, size_t size) { CHECK(size == 0u || __CPROVER_r_ok(from, size), "READ: inside the memory"); }
static void check_write(const void *to, size_t size) { CHECK(size == 0u || __CPROVER_w_ok(to, size), "WRITE: inside the memory"); }

/* ------------------------------------------------------------------------------------------------ the groups with a whole small flash */
#if defined(GROUP_whole) || defined(GROUP_record) || defined(GROUP_presets) || defined(GROUP_settings) || defined(GROUP_journal) || defined(GROUP_update)
#if defined(GROUP_whole) || defined(GROUP_presets)
#include "flash_update_presets.h"
#include "preset_record_small.h"
#include "preset_store_small.h"
#ifdef GROUP_whole
#define CRC_BYTES 36u           /* the longest piece a checksum is made of */
#define CRC_LENGTHS(X) X(36)
#endif
#elif defined(GROUP_record)
#include "flash_update_presets.h"
#define CRC_BYTES 36u
#define CRC_LENGTHS(X) X(9) X(16) X(36)
#elif defined(GROUP_settings)
#include "flash_update_settings.h"
#include "settings_record_small.h"
#include "storage/settings_store.h"
#elif defined(GROUP_update)
#include "flash_update_plain.h"
#else
#include "flash_update_journal.h"
#define CRC_BYTES 40u
#define CRC_LENGTHS(X) X(12) X(40)
#endif

/* Byte by byte, with the same checks: CBMC's own are far slower here. */
static void *copy_bytes(void *to, const void *from, size_t size)
{
    check_read(from, size);
    check_write(to, size);
    for (size_t i = 0u; i < size; ++i) ((uint8_t *)to)[i] = ((const uint8_t *)from)[i];
    return to;
}
static void *set_bytes(void *to, int value, size_t size)
{
    check_write(to, size);
    for (size_t i = 0u; i < size; ++i) ((uint8_t *)to)[i] = (uint8_t)value;
    return to;
}
static int compare_bytes(const void *a, const void *b, size_t size)
{
    int different = 0;
    check_read(a, size);
    check_read(b, size);
    for (size_t i = 0u; i < size; ++i) if (((const uint8_t *)a)[i] != ((const uint8_t *)b)[i]) different = 1;
    return different;
}
#define memcpy copy_bytes
#define memset set_bytes
#define memcmp compare_bytes

#ifdef CRC_LENGTHS
typedef unsigned __CPROVER_bitvector[CRC_BYTES * 8u] crc_input_t;
/* One unknown function for each length that occurs (CRC_LENGTHS). */
#define CRC_FUNCTION(n) uint32_t __CPROVER_uninterpreted_crc_##n(crc_input_t bytes);
#define CRC_CASE(n) case n: return __CPROVER_uninterpreted_crc_##n(bytes);
CRC_LENGTHS(CRC_FUNCTION)
static uint32_t crc_any(const void *data, size_t size)
{
    crc_input_t bytes = 0;
    check_read(data, size);
    for (size_t i = 0u; i < CRC_BYTES; ++i) bytes = bytes << 8 | (crc_input_t)(i < size ? ((const uint8_t *)data)[i] : 0u);
    switch (size) { CRC_LENGTHS(CRC_CASE) }
    CHECK(false, "MODEL: every length is in CRC_LENGTHS");
    return nondet_u32();
}
#endif
static uint32_t word(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

#define SECTOR GP100_FLASH_SECTOR_SIZE
#define PAGE GP100_FLASH_PAGE_SIZE
static bool g_noise;                        /* an erase left more than some bits that are already 1 */
static bool g_power, g_trouble;             /* power is there; something was not done whole */
#if defined(GROUP_whole) || defined(GROUP_presets)
#define FLASH_BYTES GP100_PRESET_STORE_BYTES    /* one of the two regions; the other one is g_elsewhere */
#elif defined(GROUP_settings)
#define FLASH_BYTES GP100_SETTINGS_STORE_BYTES
#elif defined(GROUP_record)
#define FLASH_BYTES SECTOR
#elif defined(GROUP_update)
#define FLASH_BYTES (2u * SECTOR)
#else
#define FLASH_BYTES (4u * SECTOR)       /* two to write to, then the two of the journal */
#endif
static uint8_t flash[FLASH_BYTES];
static size_t place(uint32_t address);      /* address -> index in flash[], FLASH_BYTES = outside */
static bool whole_or_cut(void)
{
    if (nondet_bool()) return true;
    g_trouble = true;
    g_power = nondet_bool();
    return false;
}

#if defined(CRC_LENGTHS) || defined(GROUP_update)      /* -------------------------------- a flash of bytes */
typedef enum { ONES, ZEROS, NOISE } torn_t;
#ifdef GROUP_journal
static bool g_copyErased;       /* not in the proofs of the start: closed_check does it there, and the solver has less to do */
#endif
static void no_chance(torn_t how, size_t at, const uint8_t *before);        /* a torn erase of the sector at flash[at] */
static void no_chance_page(size_t at, const uint8_t *data);                 /* a torn write of `data` at flash[at] */
#ifdef GROUP_journal
#define OUTSIDE(at) if ((at) >= FLASH_BYTES) return false    /* board/flash_storage.c refuses it, see flash_gate.c */
#else
#define OUTSIDE(at)
#endif

#if !defined(GROUP_journal) && !defined(GROUP_update)
/* Written out here on purpose, not taken from flash_commit.c: tag, generation, its opposite, checksum, its opposite. */
static bool good(const uint8_t *commit, uint32_t tag, uint32_t sum)
{
    return word(commit) == tag && word(commit + 8) == ~word(commit + 4) && word(commit + 12) == sum && word(commit + 16) == ~sum;
}
/* What a cut-off erase does not do by chance: change the data of a record to other data with the same checksum, or make a good record of
 * something that was none (a write that was cut off earlier, for example). That it cannot change the words behind the data is proved. */
static void no_chance_page(size_t at, const uint8_t *data) { (void)at; (void)data; }
static void torn_record(torn_t how, const uint8_t *before, const uint8_t *commit_before, const uint8_t *now, const uint8_t *commit_now, size_t size, uint32_t tag)
{
    const uint32_t sum = crc_any(now, size);
    const bool was_good = good(commit_before, tag, crc_any(before, size));
    if (how == NOISE || !was_good) NO_CHANCE(!good(commit_now, tag, sum));
    else if (compare_bytes(now, before, size) != 0) NO_CHANCE(sum != word(commit_before + 12));
}
#endif
static bool flash_read(void *context, uint32_t address, uint8_t *data, size_t size)
{
    const size_t at = place(address);
    (void)context;
    OUTSIDE(at);
    CHECK(at < FLASH_BYTES && at % PAGE == 0u && size <= FLASH_BYTES - at, "PLACE: reads inside the store");
    check_write(data, size);
    /* Here and below: fixed places with an `if` each, much faster than one that depends on the address. */
    for (size_t c = 0u; c < FLASH_BYTES; c += PAGE) {
        if (c != at) continue;
        for (size_t i = 0u; i < size; ++i) data[i] = c + i < FLASH_BYTES ? flash[c + i] : 0u;
    }
    return true;
}
static bool flash_erase(void *context, uint32_t address)
{
    const size_t at = place(address);
    const torn_t how = nondet_u8() % 3u;
    uint8_t before[SECTOR], random[SECTOR];
    (void)context;
    OUTSIDE(at);
    CHECK(at < FLASH_BYTES && at % SECTOR == 0u, "PLACE: erases a sector inside the store");
    ASSUME(at < FLASH_BYTES && at % SECTOR == 0u);
    if (!g_power) return nondet_bool();
    const bool whole = whole_or_cut();
    for (size_t c = 0u; c < FLASH_BYTES; c += SECTOR) {
        if (c != at) continue;
        for (size_t i = 0u; i < SECTOR; ++i) {
            before[i] = flash[c + i];
            flash[c + i] = whole ? 0xffu : how == ONES ? flash[c + i] | random[i] : how == ZEROS ? flash[c + i] & random[i] : random[i];
        }
    }
    if (!whole) no_chance(how, at, before);
#ifdef GROUP_journal
    else if (g_copyErased) no_chance(ONES, at, before);       /* also of an empty copy: see there */
#endif
    return whole;
}
static bool flash_program(void *context, uint32_t address, const uint8_t *data, size_t size)
{
    const size_t at = place(address);
    uint8_t random[PAGE];
    (void)context;
    OUTSIDE(at);
    CHECK(at < FLASH_BYTES && at % PAGE == 0u && size == PAGE, "PLACE: writes a page inside the store");
    ASSUME(at < FLASH_BYTES && at % PAGE == 0u && size == PAGE);
    check_read(data, size);
    if (!g_power) return nondet_bool();
    const bool whole = whole_or_cut();
    for (size_t c = 0u; c < FLASH_BYTES; c += PAGE) {
        if (c != at) continue;
        for (size_t i = 0u; i < PAGE; ++i) flash[c + i] &= whole ? data[i] : data[i] | random[i];
    }
    if (!whole) no_chance_page(at, data);
    return whole;
}
static gp100_flash_update_hooks_t g_hooks = {.read = flash_read, .erase_sector = flash_erase, .program_page = flash_program};
/* gp100_flash_program_erased_range for a piece at the start of a page, as all callers here have it. proof_page proves that it does this. */
gp100_flash_update_result_t page_check(const gp100_flash_update_hooks_t *hooks, uint8_t *page, size_t page_size, uint32_t address,
                                       const uint8_t *data, size_t size)
{
    CHECK(hooks == &g_hooks && page_size >= PAGE && address % PAGE == 0u && size != 0u && size <= PAGE, "PIECE: from the start of a page");
    check_read(data, size);
    check_write(page, PAGE);
    for (size_t i = 0u; i < PAGE; ++i) page[i] = i < size ? data[i] : 0xffu;
    return flash_program(NULL, address, page, PAGE) ? GP100_FLASH_UPDATE_OK : GP100_FLASH_UPDATE_PROGRAM_FAILED;
}
static void any_flash(void)
{
    __CPROVER_havoc_object(flash);
    g_power = true;
    g_trouble = false;
}
#else       /* -------------------------------- a flash of records (flash_commit.h), as proof_torn_erase and proof_written allow */
/* `good`: gp100_flash_commit_read takes it. Three times, because the settings have three lengths with the same tag: proved for each. */
#if defined(GROUP_presets)
#define RECORD SECTOR
#define KIND(size) 0u
#else
#define RECORD GP100_SETTINGS_STORE_SLOT_BYTES
#define KIND(size) ((size) == GP100_SETTINGS_CLICK_RECORD_SIZE ? 1u : (size) == GP100_SETTINGS_OUTPUTS_RECORD_SIZE + GP100_SETTINGS_TUNER_BYTES ? 2u : 0u)
#endif
#define RECORDS (FLASH_BYTES / RECORD)
static struct { bool good[3], erased; uint32_t tag, generation; } g_records[RECORDS];
bool read_check(const uint8_t *slot, size_t size, uint32_t tag, uint32_t *generation)
{
    const size_t at = (size_t)(slot - flash);
    CHECK(__CPROVER_same_object(slot, flash) && at < FLASH_BYTES && at % RECORD == 0u, "PLACE: looks at a record of the store");
    if (g_records[at / RECORD].tag != tag || !g_records[at / RECORD].good[KIND(size)]) return false;
    *generation = g_records[at / RECORD].generation;
    return true;
}
bool write_check(const gp100_flash_update_hooks_t *hooks, uint32_t address, const uint8_t *data, size_t size, uint32_t tag, uint32_t generation)
{
    const size_t at = place(address);
    (void)hooks;
    CHECK(at < FLASH_BYTES && at % RECORD == 0u && size <= RECORD - PAGE, "PLACE: writes a record inside the store");
    check_read(data, size);
    if (!g_power) return nondet_bool();
    const bool whole = whole_or_cut();
    for (size_t k = 0u; k < RECORDS; ++k) {
        if (k != at / RECORD) continue;
        CHECK(g_records[k].erased, "ERASED: writes only to erased flash");
        /* Not done whole: nothing, something broken, or all of it. */
        g_records[k].good[0] = whole || nondet_bool();
        g_records[k].good[1] = g_records[k].good[0] && nondet_bool();
        g_records[k].good[2] = g_records[k].good[0] && nondet_bool();
        g_records[k].erased = !g_records[k].good[0] && nondet_bool();
        g_records[k].tag = tag;
        g_records[k].generation = generation;
        for (size_t i = 0u; i < RECORD - PAGE; ++i) flash[k * RECORD + i] = i < size ? data[i] : nondet_u8();
    }
    return whole;
}
static bool flash_erase(void *context, uint32_t address)
{
    const size_t at = place(address);
    (void)context;
    CHECK(at < FLASH_BYTES && at % SECTOR == 0u, "PLACE: erases a sector inside the store");
    if (!g_power) return nondet_bool();
    const bool whole = whole_or_cut();
    for (size_t k = 0u; k < RECORDS; ++k) {
        if (k * RECORD / SECTOR != at / SECTOR) continue;
        /* Torn: a record is still whole, or it is none. */
        for (size_t i = 0u; i < 3u; ++i) g_records[k].good[i] = !whole && g_records[k].good[i] && nondet_bool();
        g_records[k].erased = whole || (!g_records[k].good[0] && !g_records[k].good[1] && !g_records[k].good[2] && nondet_bool());
    }
    return whole;
}
bool erased_check(const uint8_t *data, size_t size)
{
    const size_t at = (size_t)(data - flash);
    bool erased = true;
    CHECK(__CPROVER_same_object(data, flash) && at % RECORD == 0u && size % RECORD == 0u && at < FLASH_BYTES && size <= FLASH_BYTES - at, "PLACE: looks inside the store");
    for (size_t k = 0u; k < RECORDS; ++k) erased = erased && (k * RECORD < at || k * RECORD >= at + size || g_records[k].erased);
    return erased;
}
static bool no_call(void) { CHECK(false, "MODEL: only flash_commit.c reads and writes"); return false; }
static bool flash_read(void *context, uint32_t address, uint8_t *data, size_t size) { (void)context; (void)address; (void)data; (void)size; return no_call(); }
static bool flash_program(void *context, uint32_t address, const uint8_t *data, size_t size) { (void)context; (void)address; (void)data; (void)size; return no_call(); }
static const gp100_flash_update_hooks_t g_hooks = {.read = flash_read, .erase_sector = flash_erase, .program_page = flash_program};
static void any_flash(void)
{
    __CPROVER_havoc_object(flash);
    __CPROVER_havoc_object(g_records);
    for (size_t k = 0u; k < RECORDS; ++k) ASSUME(!g_records[k].erased || (!g_records[k].good[0] && !g_records[k].good[1] && !g_records[k].good[2]));
    g_power = true;
    g_trouble = false;
}
#endif
#endif

/* ------------------------------------------------------------------------------------------------ one record with its checksum */
#ifdef GROUP_record
#include "storage/preset_record.h"
#define gp100_crc32 crc_any
#include "storage/flash_update.c"
#include "storage/flash_commit.c"
#define COMMIT(size) (((size) + PAGE - 1u) / PAGE * PAGE)
#define BASE UINT32_C(0x1200)
static size_t place(uint32_t address) { return address >= BASE && address - BASE < FLASH_BYTES ? address - BASE : FLASH_BYTES; }
static size_t g_size;
static uint32_t g_tag;
static void no_chance(torn_t how, size_t at, const uint8_t *before)
{
    (void)at;
    torn_record(how, before, before + COMMIT(g_size), flash, flash + COMMIT(g_size), g_size, g_tag);
}
/* A cut-off erase: the record is whole, or it is none. */
static void torn_erase(size_t size)
{
    uint8_t before[SECTOR];
    uint32_t old, now;
    any_flash();
    g_size = size;
    g_tag = nondet_u32();
    ASSUME(g_tag != UINT32_MAX);
    for (size_t i = 0u; i < SECTOR; ++i) before[i] = flash[i];
    const bool was = gp100_flash_commit_read(flash, size, g_tag, &old);
    const bool done = flash_erase(NULL, BASE), is = gp100_flash_commit_read(flash, size, g_tag, &now);
    if (is) REACHED();
    CHECK(!is || (!done && was && now == old && memcmp(flash, before, size) == 0), "ERASE: a record is whole or none");
}
/* A cut-off write: nothing, or all of it. `other`: another length that the same place is read with. */
static void written(size_t size, size_t other)
{
    uint8_t data[CRC_BYTES];
    uint32_t generation = nondet_u32(), got;
    const uint32_t tag = nondet_u32(), wrong = nondet_u32();
    any_flash();
    ASSUME(tag != UINT32_MAX && wrong != UINT32_MAX && wrong != tag && gp100_flash_bytes_are_erased(flash, COMMIT(size) + PAGE));
    const bool done = gp100_flash_commit_write(&g_hooks, BASE, data, size, tag, generation);
    const bool is = gp100_flash_commit_read(flash, size, tag, &got);
    if (!g_power) REACHED();
    CHECK(!is || (got == generation && memcmp(flash, data, size) == 0), "WRITE: a record is whole or none");
    CHECK(is || !done || !g_power, "WRITTEN: what was written is there");
    CHECK(done || g_trouble, "WRITES when the flash does its work");
    /* A tag of which a bit is missing can be the tag of another length (OGS1 and OGS3). Then only the checksum tells them apart. */
    if (other != size) NO_CHANCE(crc_any(flash, other) != crc_any(data, size));
    CHECK(other == size || !gp100_flash_commit_read(flash, other, wrong, &got), "TAG: nothing of another kind");
    CHECK(is || !gp100_flash_commit_read(flash, other, tag, &got), "LENGTH: a broken one has no other length either");
}
/* page_check: any piece at the start of a page. */
static uint8_t g_piece[PAGE];
static size_t g_piece_size;
static uint32_t g_address;
static unsigned g_calls;
static bool page_hook(void *context, uint32_t address, const uint8_t *data, size_t size)
{
    (void)context;
    ++g_calls;
    CHECK(address == g_address && size == PAGE, "PAGE: this one");
    for (size_t k = 0u; k < PAGE; ++k) CHECK(data[k] == (k < g_piece_size ? g_piece[k] : 0xffu), "PAGE: the piece, then 0xff");
    return nondet_bool();
}
void proof_page(void)
{
    uint8_t page[PAGE];
    const gp100_flash_update_hooks_t hooks = {.program_page = page_hook};
    g_piece_size = nondet_size();
    g_address = nondet_u32();
    __CPROVER_havoc_object(g_piece);
    ASSUME(g_address % PAGE == 0u && g_address <= UINT32_C(0x00800000) && g_piece_size != 0u && g_piece_size <= PAGE);
    (void)gp100_flash_program_erased_range(&hooks, page, sizeof(page), g_address, g_piece, g_piece_size);
    REACHED();
    CHECK(g_calls == 1u, "PAGE: written once");
}
void proof_torn_erase_long(void) { torn_erase(36u); }
void proof_torn_erase_short(void) { torn_erase(16u); }
void proof_written_long(void) { written(36u, 36u); }
void proof_written_short(void) { written(16u, 9u); }
#endif

/* ------------------------------------------------------------------------------------------------ presets: one group of 4 in each region */
#if defined(GROUP_whole) || defined(GROUP_presets)
#include "storage/preset_record.h"
#define GP100_PATCH_CHAIN_H     /* only these two of it. What they do depends on the bytes alone, so the proof compares the bytes */
static bool gp100_patch_import(gp100_preset_record_t *record) { check_write(record, sizeof(*record)); return nondet_bool(); }
static bool g_valid;
static bool gp100_patch_validate_stored(const gp100_preset_record_t *record) { check_read(record, sizeof(*record)); return g_valid; }
#ifdef GROUP_whole      /* everything in one, the bytes too: one region only */
#define gp100_crc32 crc_any
#endif
#include "storage/flash_update.c"
#include "storage/flash_commit.c"
#include "storage/preset_store.c"
#define COMMIT ((GROUP_PAYLOAD_BYTES + PAGE - 1u) / PAGE * PAGE)
static bool g_second;       /* which region is saved to */
static size_t place(uint32_t address)
{
    const uint32_t base = g_second ? GP100_PRESET_STORE2_BASE : GP100_PRESET_STORE_BASE;
    return address >= base && address - base < FLASH_BYTES ? address - base : FLASH_BYTES;
}
#ifdef GROUP_whole
static void no_chance(torn_t how, size_t at, const uint8_t *before)
{
    uint8_t now[SECTOR];
    for (size_t c = 0u; c < FLASH_BYTES; c += SECTOR) if (c == at) copy_bytes(now, flash + c, SECTOR);
    torn_record(how, before, before + COMMIT, now, now + COMMIT, GROUP_PAYLOAD_BYTES, PRESET_STORE_TAG);
}
#endif
static uint8_t legacy[GP100_PRESET_LEGACY_BYTES];
static uint8_t g_elsewhere[GP100_PRESET_STORE_BYTES];
static void save(bool second)
{
    const gp100_preset_regions_t regions = {second ? g_elsewhere : flash, second ? flash : g_elsewhere, legacy};
    static uint8_t workspace[SECTOR];
    gp100_preset_record_t before, record, after;
    const uint16_t slot = nondet_u16(), other = nondet_u16();
    any_flash();
    __CPROVER_havoc_object(legacy);
    __CPROVER_havoc_object(workspace);
    g_second = second;
    ASSUME((slot >= GP100_PRESET_STORE_SLOTS) == second && (other >= GP100_PRESET_STORE_SLOTS) == second && other < GP100_USER_PRESETS);
    g_valid = nondet_bool();
    (void)gp100_preset_store_load(&regions, other, &before);
    const bool saved = gp100_preset_store_save(&regions, &g_hooks, workspace, slot, &record);
    (void)gp100_preset_store_load(&regions, other, &after);
    const bool is_old = memcmp(&after, &before, sizeof(after)) == 0, is_new = memcmp(&after, &record, sizeof(after)) == 0;
    if (!g_power) REACHED();
    CHECK(other == slot || is_old, "OTHERS: another preset is unchanged");
    CHECK(other != slot || is_old || is_new, "CUT: the preset is the old or the new one");
    CHECK(!saved || !g_power || other != slot || is_new, "SAVED: what was saved loads");
    CHECK(saved || g_trouble || !g_valid || slot >= GP100_USER_PRESETS, "SAVES when the flash does its work");
}
void proof_save_first(void) { save(false); }
void proof_save_second(void) { save(true); }
#endif

/* ------------------------------------------------------------------------------------------------ settings: 3 sectors of 2 records */
#ifdef GROUP_settings
#include "storage/preset_record.h"
#include "storage/settings_record.h"
static bool g_has_legacy;
static gp100_settings_record_t g_legacy;
static bool legacy_check(const uint8_t *region, size_t size, gp100_settings_record_t *record, size_t *slot, uint32_t *repairs, gp100_settings_format_t *format)
{
    (void)region; (void)size; (void)slot; (void)repairs; (void)format;
    if (g_has_legacy) *record = g_legacy;
    return g_has_legacy;
}
static bool set_check(gp100_settings_record_t *record, gp100_settings_field_t field, int16_t value) { (void)field; (void)value; record->bytes[1] = 1u; return true; }
static void update_check(gp100_settings_record_t *record) { record->bytes[3] = record->bytes[0] ^ record->bytes[1]; }
#define gp100_settings_find_latest_compatible legacy_check
#define gp100_settings_set_i16 set_check
#define gp100_settings_update_crc update_check
#include "storage/flash_update.c"
#include "storage/flash_commit.c"
#include "storage/settings_store.c"
static size_t place(uint32_t address)
{
    return address >= GP100_SETTINGS_STORE_BASE && address - GP100_SETTINGS_STORE_BASE < FLASH_BYTES ? address - GP100_SETTINGS_STORE_BASE : FLASH_BYTES;
}
static uint32_t g_top;      /* one more than the newest number in the flash at the start */
static size_t length_of(size_t k)
{
    size_t length = 0u;
    for (size_t f = 0u; f < SETTINGS_FORMAT_COUNT; ++f) if (g_records[k].tag == settings_formats[f].tag && g_records[k].good[0]) length = settings_formats[f].size;
    if (length != 0u || g_records[k].tag != settings_formats[SETTINGS_FORMAT_COUNT - 1u].tag) return length;
    return g_records[k].good[1] ? GP100_SETTINGS_CLICK_RECORD_SIZE : g_records[k].good[2] ? SETTINGS_FORK_TUNER_BYTES : 0u;
}
/* `k` is what find_latest must give: the first of the newest records, or RECORDS if there is none. */
static bool is_latest(size_t k)
{
    bool right = true, any = false;
    uint32_t age = 0u;
    size_t length = 0u;
    for (size_t j = 0u; j < RECORDS; ++j) if (j == k) { age = g_top - g_records[j].generation; length = length_of(j); }
    for (size_t j = 0u; j < RECORDS; ++j) {
        if (length_of(j) == 0u) continue;
        const uint32_t other = g_top - g_records[j].generation;
        any = true;
        right = right && (age < other || (age == other && k <= j));
    }
    return k < RECORDS ? length != 0u && right : k == RECORDS && !any;
}
size_t latest_check(const uint8_t *region, uint32_t *generation, size_t *record_size)
{
    const size_t k = nondet_size();
    CHECK(region == flash, "REGION");
    ASSUME(is_latest(k));
    for (size_t j = 0u; j < RECORDS; ++j) if (j == k) { *generation = g_records[j].generation; if (record_size != NULL) *record_size = length_of(j); }
    return k;
}
static gp100_settings_record_t g_before, g_after;
static bool g_was, g_is;
static void begin(void)
{
    any_flash();
    g_top = 100u;       /* the numbers go over the point where the 32 bits start again; proof_newer: where they lie does not matter */
    g_has_legacy = nondet_bool();
    /* They count up by one per write, and after 72 writes the oldest is gone. */
    for (size_t k = 0u; k < RECORDS; ++k) g_records[k].generation = g_top - 1u - nondet_u8();
}
static bool same_as_before(void)
{
    g_is = gp100_settings_store_load(flash, flash, &g_after);
    return g_is == g_was && (!g_was || memcmp(&g_after, &g_before, sizeof(g_after)) == 0);
}
/* Which number is newer depends only on how far they are apart, so the other proofs take numbers from one place. */
void proof_newer(void)
{
    const uint32_t a = nondet_u32(), b = nondet_u32(), more = nondet_u32();
    REACHED();
    CHECK(gp100_flash_generation_newer(a, b) == gp100_flash_generation_newer(a + more, b + more), "NEWER: the distance decides");
}
void proof_find_latest(void)
{
    uint32_t generation;
    size_t length;
    begin();
    const size_t k = find_latest(flash, &generation, &length);
    REACHED();
    CHECK(is_latest(k), "LATEST: the newest one");
    CHECK(k >= RECORDS || (generation == g_records[k].generation && length == length_of(k)), "LATEST: its number and length");
}
void proof_write(void)
{
    gp100_settings_writer_t writer = {1u};
    gp100_settings_record_t record;
    begin();
    g_was = gp100_settings_store_load(flash, flash, &g_before);
    gp100_settings_record_t fresh_one = record;
    update_check(&fresh_one);
    const bool written = gp100_settings_writer_service(&writer, &record, flash, &g_hooks) == GP100_SETTINGS_WRITER_WRITTEN;
    const bool is_old = same_as_before(), is_new = g_is && memcmp(&g_after, &fresh_one, sizeof(g_after)) == 0;
    if (!g_power) REACHED();
    CHECK(is_old || is_new, "CUT: the settings are the old or the new ones");
    CHECK(!written || !g_power || is_new, "SAVED: what was saved loads");
    CHECK(written || g_trouble, "SAVES when the flash does its work");
}
void proof_prepare(void)
{
    begin();
    g_was = gp100_settings_store_load(flash, flash, &g_before);
    (void)gp100_settings_store_prepare(flash, &g_hooks);
    if (!g_power) REACHED();
    CHECK(same_as_before(), "CUT: the settings are the old ones");
}
void proof_next_sector(void)
{
    begin();
    g_was = gp100_settings_store_load(flash, flash, &g_before);
    const bool done = gp100_settings_store_erase_next_sector(flash, &g_hooks);
    if (!g_power) REACHED();
    CHECK(same_as_before(), "CUT: the settings are the old ones");
    CHECK(done ? !g_power || gp100_settings_store_next_sector_ready(flash) : g_trouble, "READY");
}
#endif

/* ------------------------------------------------------------------------------------------------ a sector with several things: the journal */
#ifdef GROUP_journal
#include "storage/preset_record.h"
#define gp100_crc32 crc_any
#include "storage/flash_update.c"
#include "storage/sector_journal.c"
#define BASE 4000u
#define COPY (2u * SECTOR)
#define HEADS (3u * SECTOR)
static size_t place(uint32_t address) { return address >= BASE && address - BASE < FLASH_BYTES ? address - BASE : FLASH_BYTES; }
/* Written out here on purpose, not taken from sector_journal.c. */
static bool head_good(size_t page) { const uint8_t *head = flash + HEADS + page * PAGE; return word(head) == 0x314a474fu && word(head + 12) == crc_any(head, 12u); }
static bool head_open(size_t page) { return word(flash + HEADS + page * PAGE + 16u) == UINT32_MAX; }
/* A head that is torn, or noise, does not by chance have the right checksum; and the sum of an erased copy is not one that an older head
 * waits for (the whole sector would have to be empty). That a used head can look open again is part of the proof. */
static void no_chance(torn_t how, size_t at, const uint8_t *before)
{
    (void)how;
    /* What an erase, whole or torn, leaves of the copy does not have the sum that a head waits for. */
    if (!g_copyErased) CHECK(at != COPY, "COPY: the start does not erase it itself");
    else if (at == COPY && compare_bytes(flash + COPY, before, SECTOR) != 0) {
        for (size_t p = 0u; p < GP100_FLASH_PAGES_PER_SECTOR; ++p) NO_CHANCE(!head_good(p) || crc_any(flash + COPY, SECTOR) != word(flash + HEADS + p * PAGE + 8u));
    }
    if (at != HEADS) return;
    for (size_t p = 0u; p < GP100_FLASH_PAGES_PER_SECTOR; ++p) {
        if (compare_bytes(flash + HEADS + p * PAGE, before + p * PAGE, 16u) != 0) NO_CHANCE(!head_good(p));
        bool empty = true;
        for (size_t i = 0u; i < SECTOR; ++i) empty = empty && flash[COPY + i] == 0xffu;
        NO_CHANCE(!empty || !head_good(p) || crc_any(flash + COPY, SECTOR) != word(flash + HEADS + p * PAGE + 8u));
    }
}
static void no_chance_page(size_t at, const uint8_t *data)
{
    for (size_t p = 0u; p < GP100_FLASH_PAGES_PER_SECTOR; ++p)
        if (at == HEADS + p * PAGE && word(data) == 0x314a474fu && compare_bytes(flash + HEADS + p * PAGE, data, 16u) != 0) NO_CHANCE(!head_good(p));
}
static bool all_closed(void)
{
    bool closed = true;
    for (size_t p = 0u; p < GP100_FLASH_PAGES_PER_SECTOR; ++p) closed = closed && !(head_good(p) && head_open(p));
    return closed;
}
/* The journal will write its copy to its sector at the next start. */
static bool fits(size_t page) { return head_good(page) && head_open(page) && word(flash + HEADS + page * PAGE + 8u) == crc_any(flash + COPY, SECTOR); }
/* gp100_flash_update keeps only sectors that hold something (proof_update: `shared`), so no open head waits for an empty copy. */
static bool copy_empty(void)
{
    bool empty = true;
    for (size_t i = 0u; i < SECTOR; ++i) empty = empty && flash[COPY + i] == 0xffu;
    return empty;
}
static bool pending(uint32_t target)
{
    bool any = false;
    for (size_t p = 0u; p < GP100_FLASH_PAGES_PER_SECTOR; ++p) {
        if (!fits(p)) continue;
        CHECK(word(flash + HEADS + p * PAGE + 4u) == target, "TARGET: only the sector that was being written");
        any = true;
    }
    return any;
}
/* Before the sector is touched: nothing is kept, or all of it. */
void proof_keep(void)
{
    uint8_t data[SECTOR], before[2u * SECTOR];
    const uint32_t target = nondet_u32();
    uint32_t page = 0u;
    any_flash();
    g_hooks.journal = BASE + COPY;
    g_copyErased = true;
    ASSUME(all_closed());       /* as every start leaves it: proof_recover_... */
    for (size_t i = 0u; i < 2u * SECTOR; ++i) before[i] = flash[i];
    const bool kept = gp100_sector_journal_keep(&g_hooks, target, data, &page);
    if (!g_power) REACHED();
    const bool waits = pending(target);
    CHECK(!waits || compare_bytes(flash + COPY, data, SECTOR) == 0, "KEEP: nothing or all of it");
    CHECK(!kept || !g_power || (waits && page >= BASE + HEADS && page - BASE - HEADS < SECTOR && page % PAGE == 0u && fits((page - BASE - HEADS) / PAGE)),
          "KEPT: the next start would write it");
    CHECK(kept || g_trouble, "KEEPS when the flash does its work");
    CHECK(compare_bytes(flash, before, 2u * SECTOR) == 0, "OTHERS: only the journal is written");
}
static bool any_fits(void) { return fits(0u) || fits(1u); }
void proof_done(void)
{
    uint8_t before[FLASH_BYTES];
    any_flash();
    g_hooks.journal = BASE + COPY;
    const size_t page = nondet_bool() ? 1u : 0u;
    ASSUME(!any_fits() || !copy_empty());
    g_copyErased = true;
    for (size_t i = 0u; i < FLASH_BYTES; ++i) before[i] = flash[i];
    const bool done = gp100_sector_journal_done(&g_hooks, BASE + HEADS + page * PAGE);
    if (!done) REACHED();
    CHECK(!done || !g_power || !fits(page), "DONE: after a true the next start leaves the sector alone");
    CHECK(done || g_trouble, "CLOSES when the flash does its work");
    /* What closed_check says about it. */
    const size_t open = HEADS + page * PAGE + 16u;
    bool others = true, clears = true, copy = true;
    for (size_t i = 0u; i < FLASH_BYTES; ++i) {
        const bool in_open = i >= open && i < open + 4u, in_copy = i >= COPY && i < COPY + SECTOR;
        if (in_open) clears = clears && (flash[i] & ~before[i]) == 0u;
        else if (in_copy) copy = copy && flash[i] == before[i];
        else others = others && flash[i] == before[i];
    }
    CHECK(others && clears, "ONLY: clears bits of its own mark");
    CHECK(copy || (g_trouble && !any_fits()), "COPY: as it was, or of no use to any head");
    CHECK(g_trouble || word(flash + open) == 0u, "MARK");
}
/* Stands in for it in the proofs of the start. */
bool closed_check(const gp100_flash_update_hooks_t *hooks, uint32_t address)
{
    (void)hooks;
    const size_t page = address == BASE + HEADS ? 0u : 1u;
    CHECK(address == BASE + HEADS + page * PAGE, "PAGE: one of the journal");
    if (!g_power) return nondet_bool();
    const bool whole = whole_or_cut();
    for (size_t p = 0u; p < GP100_FLASH_PAGES_PER_SECTOR; ++p)
        for (size_t i = 0u; i < 4u; ++i) if (p == page) flash[HEADS + p * PAGE + 16u + i] &= whole ? 0u : nondet_u8();
    if (whole) return true;
    if (nondet_bool()) {
        for (size_t i = 0u; i < SECTOR; ++i) flash[COPY + i] = nondet_u8();
        NO_CHANCE(!any_fits());
    }
    if (nondet_bool()) g_power = false;
    const bool done = nondet_bool();
    ASSUME(!done || !g_power || !fits(page));
    return done;
}
/* A start that is itself cut off leaves a journal that the next start can still use; one that is not finishes the work. */
static void recover(bool first, bool second)
{
    static uint8_t workspace[SECTOR];
    uint8_t before[3u * SECTOR];
    any_flash();
    g_hooks.journal = BASE + COPY;
    /* Any sector would do. That an open entry names the one that was being written is proof_keep's TARGET. */
    for (size_t p = 0u; p < GP100_FLASH_PAGES_PER_SECTOR; ++p) ASSUME(!fits(p) || word(flash + HEADS + p * PAGE + 4u) == BASE);
    for (size_t i = 0u; i < 3u * SECTOR; ++i) before[i] = flash[i];
    ASSUME((!first && !second) || !copy_empty());
    ASSUME(fits(0u) == first && fits(1u) == second);        /* a proof for each, or the solver takes too long */
    const bool waited = first || second;
    (void)gp100_sector_journal_recover(&g_hooks, workspace);
    if (g_trouble) REACHED();
    CHECK(pending(BASE) ? waited : compare_bytes(flash, waited ? before + COPY : before, SECTOR) == 0, "RECOVER: finished, or still to do");
    CHECK(g_trouble || all_closed(), "CLOSED: nothing is left open");
    CHECK(compare_bytes(flash + SECTOR, before + SECTOR, SECTOR) == 0, "OTHERS: no other sector is written");
}
void proof_recover_none(void) { recover(false, false); }
void proof_recover_first(void) { recover(true, false); }
void proof_recover_second(void) { recover(false, true); }
void proof_recover_both(void) { recover(true, true); }
#endif

/* gp100_flash_update, with the journal as proved above: what was kept is there after the next start. */
#ifdef GROUP_update
/* Its copies and comparisons begin anywhere in the sector's copy. Again fixed places with an `if` each. */
static uint8_t workspace[SECTOR];
static size_t in_workspace(const void *p, size_t size)
{
    const size_t at = (size_t)((const uint8_t *)p - workspace);
    CHECK(__CPROVER_same_object(p, workspace) && at <= SECTOR && size <= SECTOR - at, "WORKSPACE: inside it");
    return at;
}
static void *copy_into(void *to, const void *from, size_t size)
{
    const size_t at = in_workspace(to, size);
    check_read(from, size);
    for (size_t k = 0u; k < SECTOR; ++k) if (k >= at && k - at < size) workspace[k] = ((const uint8_t *)from)[k - at];
    return to;
}
static int compare_with(const void *a, const void *b, size_t size)
{
    const size_t at = in_workspace(a, size);
    int different = 0;
    check_read(b, size);
    for (size_t k = 0u; k < SECTOR; ++k) if (k >= at && k - at < size && workspace[k] != ((const uint8_t *)b)[k - at]) different = 1;
    return different;
}
bool erased_check(const uint8_t *data, size_t size)
{
    const size_t at = in_workspace(data, size);
    bool erased = true;
    for (size_t k = 0u; k < SECTOR; ++k) if (k >= at && k - at < size && workspace[k] != 0xffu) erased = false;
    return erased;
}
#undef memcpy
#undef memcmp
#define memcpy copy_into
#define memcmp compare_with
#include "storage/flash_update.c"
#include "storage/sector_journal.h"
#define BASE UINT32_C(0x1000)
#define JOURNAL UINT32_C(0x5000)
static size_t place(uint32_t address) { return address >= BASE && address - BASE < FLASH_BYTES ? address - BASE : FLASH_BYTES; }
static void no_chance(torn_t how, size_t at, const uint8_t *before) { (void)at; (void)before; if (how != ONES) g_noise = true; }
static void no_chance_page(size_t at, const uint8_t *data) { (void)at; (void)data; }
static bool g_waits;
static size_t g_target;
static uint8_t g_kept[SECTOR];
bool keep_check(const gp100_flash_update_hooks_t *hooks, uint32_t target, const uint8_t *data, uint32_t *page)
{
    CHECK(hooks->journal == JOURNAL && place(target) < FLASH_BYTES && target % SECTOR == 0u, "PLACE: keeps a sector of the store");
    CHECK(!g_waits || !g_power, "JOURNAL: one sector at a time");
    *page = JOURNAL + SECTOR;
    if (!g_power) return nondet_bool();
    const bool whole = whole_or_cut();
    g_waits = whole || nondet_bool();
    g_target = place(target);
    copy_bytes(g_kept, data, SECTOR);
    return whole;
}
bool done_check(const gp100_flash_update_hooks_t *hooks, uint32_t page)
{
    (void)hooks;
    CHECK(page == JOURNAL + SECTOR || !g_power, "JOURNAL: closes its own entry");
    if (!g_power) return nondet_bool();
    /* proof_done: true with the power on means closed. */
    const bool done = whole_or_cut() || nondet_bool();
    g_waits = (!done || !g_power) && nondet_bool();
    return done;
}
void proof_erased(void)
{
    const size_t at = nondet_size(), size = nondet_size();
    __CPROVER_havoc_object(workspace);
    ASSUME(at <= SECTOR && size <= SECTOR - at);
    REACHED();
    CHECK(gp100_flash_bytes_are_erased(workspace + at, size) == erased_check(workspace + at, size), "ERASED");
}
static void update(bool across)
{
    uint8_t old[FLASH_BYTES], data[FLASH_BYTES];
    const size_t at = nondet_size(), size = nondet_size(), sector = nondet_bool() ? 1u : 0u;
    any_flash();
    g_hooks.journal = JOURNAL;
    ASSUME(at < FLASH_BYTES && size != 0u && size <= FLASH_BYTES - at && (at % SECTOR + size > SECTOR) == across);
    for (size_t i = 0u; i < FLASH_BYTES; ++i) old[i] = flash[i];
    const bool updated = gp100_flash_update(&g_hooks, workspace, sizeof(workspace), BASE + at, data, size) == GP100_FLASH_UPDATE_OK;
    if (!g_power) REACHED();
    bool is_old = true, is_new = true, beside = true, alone = true;
    for (size_t i = 0u; i < SECTOR; ++i) {
        const size_t here = sector * SECTOR + i;
        const bool inside = here >= at && here - at < size;
        const uint8_t now = g_waits && g_target == sector * SECTOR ? g_kept[i] : flash[here];      /* after the next start */
        is_old = is_old && now == old[here];
        is_new = is_new && now == (inside ? data[here - at] : old[here]);
        beside = beside && (inside || now == old[here]);
        alone = alone && (inside || old[here] == 0xffu);
    }
    /* A piece into empty flash, or one with only empty flash around it, goes without the journal: then only the piece itself can be torn. */
    CHECK(beside || (alone && g_noise), "CUT: what else is in the sector is unchanged");
    bool was_empty = true;
    for (size_t i = 0u; i < SECTOR; ++i) {
        const size_t here = sector * SECTOR + i;
        was_empty = was_empty && (here < at || here - at >= size || old[here] == 0xffu);
    }
    CHECK(is_old || is_new || alone || was_empty, "CUT: a shared sector is the old or the new one");
    CHECK(is_new || !updated || !g_power, "UPDATED: what was written is there");
    CHECK(updated || g_trouble, "UPDATES when the flash does its work");
    CHECK(!updated || !g_power || !g_waits, "CLOSED: the next start does not write over what is saved later");
}
void proof_update(void) { update(false); }
void proof_across(void) { update(true); }
#endif

/* ------------------------------------------------------------------------------------------------ saved loops: 5 sectors, 3 entries */
#if defined(GROUP_loops) || defined(GROUP_loop_parts)
#ifdef GROUP_loops
#include "flash_update_loops.h"
#include "user_store_small.h"
#else
#include "storage/user_store.h"
#endif
static gp100_user_store_t store;
static void any_bytes(void *to, size_t size)
{
    check_write(to, size);
    if (__CPROVER_same_object(to, &store)) {
        /* The sector being filled and the info of the new entry: any bytes from the start of every proof, and they may stay so. */
        const size_t at = (size_t)((uint8_t *)to - (uint8_t *)&store), sector = offsetof(gp100_user_store_t, sector), info = offsetof(gp100_user_store_t, next.info);
        CHECK((at >= sector && size <= sizeof(store.sector) && at - sector <= sizeof(store.sector) - size) || (at == info && size == sizeof(store.next.info)),
              "WRITE: inside the sector's copy or the info");
        return;
    }
    if (size != 0u) __CPROVER_havoc_slice(to, size);
}
static void *copy_check(void *to, const void *from, size_t size) { check_read(from, size); any_bytes(to, size); return to; }
static int compare_check(const void *a, const void *b, size_t size) { check_read(a, size); check_read(b, size); return nondet_int(); }
static uint32_t g_sum;
uint32_t crc_check(uint32_t crc, const uint8_t *data, size_t size) { (void)crc; check_read(data, size); g_sum = nondet_u32(); return g_sum; }
#define memcpy copy_check
#define memcmp compare_check
/* A struct becomes zero, bytes become any value. */
#define memset(to, value, size) ({ __typeof__(*(to)) zero_ = {0}; if ((value) == 0) { check_write((to), (size)); *(to) = zero_; } else any_bytes((to), (size)); (void)0; })
#endif

#ifdef GROUP_loop_parts         /* the parts, with the real sizes */
#define gp100_flash_bytes_are_erased(data, size) (check_read((data), (size)), nondet_bool())
#include "storage/user_store.c"
static size_t g_sector;
static bool erase_hook(void *context, uint32_t address)
{
    (void)context;
    REACHED();
    CHECK(address == GP100_USER_STORE_BASE + g_sector * GP100_FLASH_SECTOR_SIZE, "PLACE: erases this sector");
    return nondet_bool();
}
static bool program_hook(void *context, uint32_t address, const uint8_t *data, size_t size)
{
    (void)context;
    REACHED();
    CHECK(address >= GP100_USER_STORE_BASE + g_sector * GP100_FLASH_SECTOR_SIZE && size == GP100_FLASH_PAGE_SIZE && address % size == 0u &&
          address - GP100_USER_STORE_BASE - g_sector * GP100_FLASH_SECTOR_SIZE <= GP100_FLASH_SECTOR_SIZE - size, "PLACE: writes a page of this sector");
    check_read(data, size);
    return nondet_bool();
}
static const gp100_flash_update_hooks_t g_hooks = {.erase_sector = erase_hook, .program_page = program_hook};
static void some_store(void)
{
    store.hooks = &g_hooks;
    g_sector = nondet_size();
    ASSUME(g_sector < GP100_USER_STORE_SECTORS);
    /* Of the area only this sector is there: to look at another one is an error. */
    store.flash = (const uint8_t *)fresh(GP100_FLASH_SECTOR_SIZE) - g_sector * GP100_FLASH_SECTOR_SIZE;
}
void proof_read_head(void)
{
    gp100_user_entry_t entry;
    some_store();
    if (read_head(&store, g_sector, &entry)) {
        REACHED();
        CHECK(entry.head == g_sector && entry.length != 0u && entry.sectors == sectors_for(entry.length) && entry.sectors < GP100_USER_STORE_SECTORS &&
              entry.name[GP100_USER_STORE_NAME_BYTES - 1u] == '\0', "HEAD: what it gives is possible");
    }
}
void proof_erase(void) { some_store(); (void)erase(&store, g_sector); }
void proof_program(void)
{
    const size_t first = nondet_size(), end = nondet_size();
    some_store();
    ASSUME(first < end && end <= GP100_FLASH_PAGES_PER_SECTOR);
    (void)program(&store, g_sector, first, end);
}
#endif

#ifdef GROUP_loops
#define gp100_flash_bytes_are_erased(data, size) (check_read((data), (size)), nondet_bool())
#include "storage/user_store.c"
#define SECTORS GP100_USER_STORE_SECTORS
#define ENTRIES GP100_USER_STORE_ENTRIES
/* What read_head finds in each sector, instead of the bytes: any combination that proof_read_head allows. */
static struct { bool good; uint16_t sectors, list[SECTORS]; uint32_t length, id; } g_heads[SECTORS];
static bool g_power, g_restart;
static bool g_taken[SECTORS];           /* belongs to an entry that must not be touched */
bool head_check(const gp100_user_store_t *s, size_t sector, gp100_user_entry_t *entry)
{
    gp100_user_entry_t any;
    (void)s;
    CHECK(sector < SECTORS, "SECTOR: inside the area");
    ASSUME(sector < SECTORS);
    *entry = any;
    entry->head = (uint16_t)sector;
    entry->sectors = g_heads[sector].sectors;
    entry->length = g_heads[sector].length;
    entry->id = g_heads[sector].id;
    return g_heads[sector].good;
}
/* Only for the sector lists: read_head is not here. */
uint16_t list_check(const uint8_t *p)
{
    CHECK(__CPROVER_same_object(p, store.flash), "LIST");
    const size_t at = (size_t)(p - store.flash), sector = at / GP100_FLASH_SECTOR_SIZE, i = (at % GP100_FLASH_SECTOR_SIZE - kList) / 2u;
    CHECK(sector < SECTORS && at % GP100_FLASH_SECTOR_SIZE >= kList && i < g_heads[sector].sectors, "LIST: inside the entry's list");
    ASSUME(sector < SECTORS && i < SECTORS);
    return g_heads[sector].list[i];
}
static bool whole_or_cut(void) { if (!nondet_bool()) { g_power = g_power && nondet_bool(); return false; } return true; }
bool erase_check(gp100_user_store_t *s, size_t sector)
{
    (void)s;
    CHECK(sector < SECTORS && !g_taken[sector], "OTHERS: erases no sector of another entry");
    ASSUME(sector < SECTORS);
    if (!g_power) return nondet_bool();
    const bool whole = whole_or_cut();
    /* Torn: the head is still whole, or its checksum is wrong. */
    g_heads[sector].good = !whole && g_heads[sector].good && nondet_bool();
    return whole;
}
static uint16_t half(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static bool g_finishing;
bool program_check(gp100_user_store_t *s, size_t sector, size_t first, size_t end)
{
    CHECK(sector < SECTORS && !g_taken[sector], "OTHERS: writes no sector of another entry");
    CHECK(first < end && end <= GP100_FLASH_PAGES_PER_SECTOR, "PAGES: inside the sector");
    ASSUME(sector < SECTORS);
    if (!g_power) return nondet_bool();
    const bool whole = whole_or_cut(), head = g_finishing && sector == s->next.head;
    if (!head) {
        /* Data. That it does not look like a head is an assumption (NO_CHANCE), only for what a restart finds. */
        g_heads[sector].good = !g_restart && nondet_bool();
        if (g_heads[sector].good) ASSUME(g_heads[sector].length != 0u && g_heads[sector].sectors == sectors_for(g_heads[sector].length) && g_heads[sector].sectors < SECTORS);
        return whole;
    }
    if (first != 0u) {
        for (size_t i = 0u; i < SECTORS; ++i) g_heads[sector].list[i] = half(s->sector + kList + 2u * i);
        return whole;
    }
    if (whole) {
        g_heads[sector].sectors = half(s->sector + kSectors);
        g_heads[sector].length = (uint32_t)half(s->sector + kLength) | (uint32_t)half(s->sector + kLength + 2u) << 16;
        g_heads[sector].id = (uint32_t)half(s->sector + kId) | (uint32_t)half(s->sector + kId + 2u) << 16;
        g_heads[sector].good = ((uint32_t)half(s->sector + kHeadCrc) | (uint32_t)half(s->sector + kHeadCrc + 2u) << 16) == g_sum;
        CHECK(g_heads[sector].good && g_heads[sector].length == s->next.length && g_heads[sector].sectors == s->next.sectors, "HEAD: as begun");
    }
    return whole;
}
/* Every sector belongs to one entry at most, and the map and the count of free ones say the same. */
static bool store_ok(const gp100_user_store_t *s)
{
    uint8_t owners[SECTORS] = {0};
    unsigned empty = 0u;
    bool ok = s->count <= ENTRIES;
    if (s->flash == NULL) return s->count == 0u && s->free_sectors == 0u && !s->writing;
    for (size_t i = 0u; i < ENTRIES; ++i) {
        if (i >= s->count) continue;
        const size_t head = s->heads[i];
        if (head >= SECTORS || !g_heads[head].good) { ok = false; continue; }
        ++owners[head];
        for (size_t j = 0u; j < SECTORS; ++j) {
            if (j >= g_heads[head].sectors) continue;
            if (g_heads[head].list[j] >= SECTORS) ok = false; else ++owners[g_heads[head].list[j]];
        }
    }
    for (size_t k = 0u; k < SECTORS; ++k) {
        const unsigned used = s->used[k / 8u] >> (k % 8u) & 1u;
        ok = ok && owners[k] == used;
        empty += 1u - used;
    }
    ok = ok && s->free_sectors == empty;
    if (!s->writing) return ok;
    ok = ok && s->count < ENTRIES && s->next.length != 0u && s->next.sectors == sectors_for(s->next.length) && s->next.sectors < SECTORS &&
         s->written <= s->next.length && s->next.head < SECTORS;
    if (!ok) return false;
    ++owners[s->next.head];
    for (size_t j = 0u; j < SECTORS; ++j) {
        if (j >= s->next.sectors) continue;
        if (s->list[j] >= SECTORS) ok = false; else ++owners[s->list[j]];
    }
    for (size_t k = 0u; k < SECTORS; ++k) ok = ok && owners[k] <= 1u;
    return ok;
}
static const gp100_flash_update_hooks_t *some_hooks(void)
{
    static gp100_flash_update_hooks_t hooks;
    hooks.erase_sector = nondet_bool() ? NULL : (bool (*)(void *, uint32_t))some_hooks;
    hooks.program_page = nondet_bool() ? NULL : (bool (*)(void *, uint32_t, const uint8_t *, size_t))some_hooks;
    return nondet_bool() ? NULL : &hooks;
}
static void any_heads(void)
{
    __CPROVER_havoc_object(g_heads);
    for (size_t k = 0u; k < SECTORS; ++k)
        ASSUME(!g_heads[k].good || (g_heads[k].length != 0u && g_heads[k].sectors == sectors_for(g_heads[k].length) && g_heads[k].sectors < SECTORS));
    g_power = true;
}
/* Any state the rule above allows. */
static void any_store(void)
{
    gp100_user_store_t any;
    any_heads();
    store = any;
    store.flash = nondet_bool() ? NULL : fresh(SECTORS * GP100_FLASH_SECTOR_SIZE);
    store.hooks = some_hooks();
    ASSUME(store_ok(&store));
    for (size_t k = 0u; k < SECTORS; ++k) g_taken[k] = is_used(&store, k);
}
void proof_init(void)
{
    any_heads();
    gp100_user_store_init(&store, nondet_bool() ? NULL : fresh(SECTORS * GP100_FLASH_SECTOR_SIZE), some_hooks());
    if (store.count != 0u) REACHED();
    CHECK(store_ok(&store), "STORE");
}
void proof_entry(void)
{
    gp100_user_entry_t entry;
    const size_t i = nondet_size();
    any_store();
    if (gp100_user_store_entry(&store, i, &entry)) { REACHED(); CHECK(i < store.count, "ENTRY: one that is there"); }
}
void proof_find(void)
{
    gp100_user_entry_t entry;
    const uint32_t id = nondet_u32();
    any_store();
    if (gp100_user_store_find(&store, id, &entry)) { REACHED(); CHECK(entry.id == id, "FIND: the right one"); }
}
void proof_read(void)
{
    gp100_user_entry_t entry;
    const size_t size = nondet_size();
    any_store();
    ASSUME(size <= 2u * GP100_FLASH_SECTOR_SIZE && gp100_user_store_entry(&store, nondet_size(), &entry));
    if (gp100_user_store_read(&store, &entry, nondet_u32(), fresh(size), size)) REACHED();
}
void proof_begin(void)
{
    any_store();
    if (gp100_user_store_begin(&store, nondet_u8(), fresh(GP100_USER_STORE_NAME_BYTES), fresh(GP100_USER_STORE_INFO_BYTES), nondet_u32())) {
        REACHED();
        CHECK(store.writing, "BEGUN");
    }
    CHECK(store_ok(&store), "STORE");
}
void proof_write(void)
{
    const size_t size = nondet_size();
    any_store();
    ASSUME(size <= 2u * GP100_FLASH_SECTOR_SIZE);
    if (gp100_user_store_write(&store, fresh(size), size)) REACHED();
    CHECK(store_ok(&store), "STORE");
}
void proof_finish(void)
{
    uint32_t id;
    any_store();
    const uint8_t count = store.count;
    g_finishing = true;
    const bool done = gp100_user_store_finish(&store, nondet_bool() ? NULL : &id);
    if (done && g_power) REACHED();
    CHECK(!g_power || store_ok(&store), "STORE");
    CHECK(!g_power || (store.count == count + (done ? 1u : 0u) && !store.writing), "FINISHED: one entry more");
}
void proof_cancel(void) { any_store(); gp100_user_store_cancel(&store); REACHED(); CHECK(store_ok(&store) && !store.writing, "STORE"); }
/* The entry that is deleted: the first one with this id. Only its head may be erased. */
static size_t deleted(uint32_t id)
{
    for (size_t i = 0u; i < ENTRIES; ++i) if (i < store.count && g_heads[store.heads[i]].id == id) return store.heads[i];
    return SECTORS;
}
void proof_delete(void)
{
    const uint32_t id = nondet_u32();
    any_store();
    const uint8_t count = store.count;
    const size_t head = deleted(id);
    if (head < SECTORS) g_taken[head] = false;
    const bool done = gp100_user_store_delete(&store, id);
    if (done && g_power) REACHED();
    CHECK(!g_power || store_ok(&store), "STORE");
    CHECK(!g_power || store.count == count - (done ? 1u : 0u), "DELETED: one entry less");
}
/* The power goes, and the next start reads the area again. Two steps: the area stays good and every entry of before is in it as it was,
 * except the deleted one (proof_cut_...); and from a good area a start takes every entry there is (proof_restart). */
static bool area_ok(void)
{
    uint8_t owners[SECTORS] = {0};
    unsigned entries = 0u;
    bool ok = true;
    for (size_t k = 0u; k < SECTORS; ++k) {
        if (!g_heads[k].good) continue;
        ++entries;
        ++owners[k];
        for (size_t j = 0u; j < SECTORS; ++j) {
            if (j >= g_heads[k].sectors) continue;
            if (g_heads[k].list[j] >= SECTORS) ok = false; else ++owners[g_heads[k].list[j]];
        }
    }
    for (size_t k = 0u; k < SECTORS; ++k) ok = ok && owners[k] <= 1u;
    return ok && entries <= ENTRIES;
}
void proof_restart(void)
{
    const size_t head = nondet_size();
    bool there = false;
    any_heads();
    ASSUME(area_ok() && head < SECTORS && g_heads[head].good);
    gp100_user_store_init(&store, fresh(SECTORS * GP100_FLASH_SECTOR_SIZE), NULL);
    for (size_t i = 0u; i < ENTRIES; ++i) there = there || (i < store.count && store.heads[i] == head);
    REACHED();
    CHECK(there, "RESTART: every entry is taken");
}
static bool g_was[SECTORS];
static uint32_t g_id[SECTORS];
static void before_cut(void)
{
    g_restart = true;
    any_store();
    for (size_t k = 0u; k < SECTORS; ++k) {
        g_was[k] = false;
        for (size_t i = 0u; i < ENTRIES; ++i) g_was[k] = g_was[k] || (i < store.count && store.heads[i] == k);
        g_id[k] = g_heads[k].id;
        /* No head that the last start did not take: only an area written by something else has one. */
        ASSUME(g_was[k] || !g_heads[k].good);
    }
}
static void after_cut(size_t but)
{
    if (!g_power) REACHED();
    for (size_t k = 0u; k < SECTORS; ++k) CHECK(!g_was[k] || k == but || (g_heads[k].good && g_heads[k].id == g_id[k]), "CUT: the other entries are still there");
    CHECK(area_ok(), "CUT: the area is good for the next start");
}
void proof_cut_write(void)
{
    const size_t size = nondet_size();
    before_cut();
    ASSUME(size <= 2u * GP100_FLASH_SECTOR_SIZE);
    (void)gp100_user_store_write(&store, fresh(size), size);
    after_cut(SECTORS);
}
void proof_cut_finish(void)
{
    before_cut();
    g_finishing = true;
    (void)gp100_user_store_finish(&store, NULL);
    after_cut(SECTORS);
}
void proof_cut_delete(void)
{
    const uint32_t id = nondet_u32();
    before_cut();
    const size_t head = deleted(id);
    if (head < SECTORS) g_taken[head] = false;
    (void)gp100_user_store_delete(&store, id);
    after_cut(head);
}
#endif

/* ------------------------------------------------------------------------------------------------ the real sizes: memory and places only */
#if defined(GROUP_real_record) || defined(GROUP_real_presets) || defined(GROUP_real_settings)
#include "storage/flash_update.h"
#include "storage/preset_record.h"
static void any_bytes(void *to, size_t size) { check_write(to, size); if (size != 0u) __CPROVER_havoc_slice(to, size); }
static void *copy_check(void *to, const void *from, size_t size) { check_read(from, size); any_bytes(to, size); return to; }
static void *set_check(void *to, size_t size) { any_bytes(to, size); return to; }
static int compare_check(const void *a, const void *b, size_t size) { check_read(a, size); check_read(b, size); return nondet_int(); }
bool erased_check(const uint8_t *data, size_t size) { check_read(data, size); return nondet_bool(); }
#define memcpy copy_check
#define memset(to, value, size) set_check((to), (size))
#define memcmp compare_check
static bool inside(uint32_t address);           /* may be erased and written */
static bool erase_hook(void *context, uint32_t address)
{
    (void)context;
    REACHED();
    CHECK(address % GP100_FLASH_SECTOR_SIZE == 0u && inside(address), "PLACE: erases a sector inside the store");
    return nondet_bool();
}
#endif

#ifdef GROUP_real_record
static uint32_t crc_any(const void *data, size_t size) { check_read(data, size); return nondet_u32(); }
#define gp100_crc32 crc_any
#include "storage/flash_update.c"
#include "storage/flash_commit.c"
#define BASE UINT32_C(0x007e7000)
#define MOST (GP100_FLASH_SECTOR_SIZE - GP100_FLASH_PAGE_SIZE)
static uint32_t g_end;
static bool inside(uint32_t address) { return address >= BASE && address < g_end; }
static bool read_hook(void *context, uint32_t address, uint8_t *data, size_t size)
{
    (void)context;
    CHECK(inside(address) && size <= g_end - address, "PLACE: reads inside the record");
    any_bytes(data, size);
    return nondet_bool();
}
void proof_read(void)
{
    uint32_t generation;
    const size_t size = nondet_size();
    ASSUME(size != 0u && size <= MOST);
    if (gp100_flash_commit_read(fresh(commit_offset(size) + GP100_FLASH_PAGE_SIZE), size, nondet_u32(), &generation)) REACHED();
}
gp100_flash_update_result_t range_check(const gp100_flash_update_hooks_t *hooks, uint8_t *page, size_t page_size, uint32_t address, const uint8_t *data, size_t size)
{
    (void)hooks;
    CHECK(address % GP100_FLASH_PAGE_SIZE == 0u && inside(address) && size != 0u && size <= GP100_FLASH_PAGE_SIZE && page_size >= GP100_FLASH_PAGE_SIZE,
          "PLACE: writes a page inside the record");
    check_read(data, size);
    any_bytes(page, GP100_FLASH_PAGE_SIZE);
    return nondet_bool() ? GP100_FLASH_UPDATE_OK : GP100_FLASH_UPDATE_PROGRAM_FAILED;
}
void proof_write(void)
{
    const gp100_flash_update_hooks_t hooks = {.read = read_hook, .erase_sector = erase_hook};
    const size_t size = nondet_size();
    ASSUME(size != 0u && size <= MOST);
    g_end = BASE + (uint32_t)commit_offset(size) + GP100_FLASH_PAGE_SIZE;
    if (gp100_flash_commit_write(&hooks, BASE, fresh(size), size, nondet_u32(), nondet_u32())) REACHED();
}
#endif

#if defined(GROUP_real_presets) || defined(GROUP_real_settings)
#include "storage/flash_commit.h"
static size_t g_record;                         /* room for one record */
bool read_check(const uint8_t *slot, size_t size, uint32_t tag, uint32_t *generation)
{
    (void)tag;
    CHECK(size != 0u && size <= g_record - GP100_FLASH_PAGE_SIZE, "RECORD: fits");
    check_read(slot, g_record);
    *generation = nondet_u32();
    return nondet_bool();
}
bool write_check(const gp100_flash_update_hooks_t *hooks, uint32_t address, const uint8_t *data, size_t size, uint32_t tag, uint32_t generation)
{
    (void)hooks; (void)tag; (void)generation;
    REACHED();
    CHECK(address % g_record == 0u && inside(address) && size != 0u && size <= g_record - GP100_FLASH_PAGE_SIZE, "PLACE: writes a record inside the store");
    check_read(data, size);
    return nondet_bool();
}
static bool read_hook(void *context, uint32_t address, uint8_t *data, size_t size) { (void)context; (void)address; any_bytes(data, size); return nondet_bool(); }
static bool page_hook(void *context, uint32_t address, const uint8_t *data, size_t size) { (void)context; (void)address; check_read(data, size); return nondet_bool(); }
static const gp100_flash_update_hooks_t g_hooks = {.read = read_hook, .erase_sector = erase_hook, .program_page = page_hook};
#endif

#ifdef GROUP_real_presets
#define GP100_PATCH_CHAIN_H
static bool gp100_patch_import(gp100_preset_record_t *record) { check_write(record, sizeof(*record)); return nondet_bool(); }
static bool gp100_patch_validate_stored(const gp100_preset_record_t *record) { return record != NULL && nondet_bool(); }
#include "storage/flash_commit.c"
#include "storage/preset_store.c"
static uint16_t g_slot;
/* Exactly the two sectors of this preset's group. */
static bool inside(uint32_t address)
{
    const uint32_t group = g_slot < 100u ? GP100_PRESET_STORE_BASE + g_slot / 4u * 0x2000u : GP100_PRESET_STORE2_BASE + (g_slot - 100u) / 4u * 0x2000u;
    return g_slot < 198u && address >= group && address - group < 0x2000u;
}
static gp100_preset_regions_t regions(void)
{
    return (gp100_preset_regions_t){fresh(GP100_PRESET_STORE_BYTES), fresh(GP100_PRESET_STORE_BYTES), fresh(GP100_PRESET_LEGACY_BYTES)};
}
void proof_load(void)
{
    gp100_preset_record_t record;
    const gp100_preset_regions_t where = regions();
    g_record = GP100_FLASH_SECTOR_SIZE;
    if (gp100_preset_store_load(&where, nondet_u16(), &record)) REACHED();
}
void proof_save(void)
{
    static uint8_t workspace[GP100_FLASH_SECTOR_SIZE];
    gp100_preset_record_t record;
    const gp100_preset_regions_t where = regions();
    g_record = GP100_FLASH_SECTOR_SIZE;
    g_slot = nondet_u16();
    (void)gp100_preset_store_save(&where, &g_hooks, workspace, g_slot, &record);
}
#endif

#ifdef GROUP_real_settings
#include "storage/settings_record.h"
static bool legacy_check(const uint8_t *region, size_t size, gp100_settings_record_t *record, size_t *slot, uint32_t *repairs, gp100_settings_format_t *format)
{
    (void)slot; (void)repairs; (void)format;
    check_read(region, size);
    any_bytes(record, sizeof(*record));
    return nondet_bool();
}
static bool set_check_i16(gp100_settings_record_t *record, gp100_settings_field_t field, int16_t value) { (void)field; (void)value; any_bytes(record, sizeof(*record)); return true; }
static void update_check(gp100_settings_record_t *record) { any_bytes(record, sizeof(*record)); }
#define gp100_settings_find_latest_compatible legacy_check
#define gp100_settings_set_i16 set_check_i16
#define gp100_settings_update_crc update_check
#include "storage/flash_commit.c"
#include "storage/settings_store.c"
static bool inside(uint32_t address) { return address >= GP100_SETTINGS_STORE_BASE && address - GP100_SETTINGS_STORE_BASE < GP100_SETTINGS_STORE_BYTES; }
size_t latest_check(const uint8_t *region, uint32_t *generation, size_t *record_size)
{
    static size_t slot = SIZE_MAX, format;       /* the same flash gives the same answer */
    check_read(region, GP100_SETTINGS_STORE_BYTES);
    if (slot == SIZE_MAX) { slot = nondet_size(); format = nondet_size(); }
    ASSUME(slot <= SETTINGS_STORE_SLOT_COUNT && format < SETTINGS_FORMAT_COUNT + 2u);
    if (slot == SETTINGS_STORE_SLOT_COUNT) return slot;
    *generation = nondet_u32();
    if (record_size != NULL) *record_size = format < SETTINGS_FORMAT_COUNT ? settings_formats[format].size :
        format == SETTINGS_FORMAT_COUNT ? GP100_SETTINGS_CLICK_RECORD_SIZE : SETTINGS_FORK_TUNER_BYTES;
    return slot;
}
static const uint8_t *region(void) { g_record = GP100_SETTINGS_STORE_SLOT_BYTES; return fresh(GP100_SETTINGS_STORE_BYTES); }
void proof_find_latest(void)
{
    uint32_t generation;
    size_t size = 0u;
    const size_t slot = find_latest(region(), &generation, &size);
    bool known = size == GP100_SETTINGS_CLICK_RECORD_SIZE || size == SETTINGS_FORK_TUNER_BYTES;
    for (size_t f = 0u; f < SETTINGS_FORMAT_COUNT; ++f) known = known || size == settings_formats[f].size;
    REACHED();
    CHECK(slot == SETTINGS_STORE_SLOT_COUNT || (slot < SETTINGS_STORE_SLOT_COUNT && known), "LATEST: a place and a length that exist");
}
void proof_load(void)
{
    gp100_settings_record_t record;
    if (gp100_settings_store_load(region(), fresh(GP100_SETTINGS_FLASH_BYTES), &record)) REACHED();
}
void proof_write(void)
{
    gp100_settings_writer_t writer = {nondet_u16()};
    gp100_settings_record_t record;
    (void)gp100_settings_writer_service(&writer, &record, region(), &g_hooks);
}
void proof_erases(void)
{
    const uint8_t *const flash = region();
    if (nondet_bool()) (void)gp100_settings_store_prepare(flash, &g_hooks);
    else (void)gp100_settings_store_erase_next_sector(flash, &g_hooks);
}
#endif
