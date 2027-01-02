/* A power cut while a user cabinet is saved: the neighbours in the same sectors stay, and every sector is the old or the new one. */
#include "audio/effects/cab/cabinet.h"
#include "storage/sector_journal.h"

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define AREA_BASE UINT32_C(0x006e0000)
#define AREA_BYTES (GP100_SECTOR_JOURNAL_BASE + GP100_SECTOR_JOURNAL_BYTES - AREA_BASE)

static uint8_t flash[AREA_BYTES], before[AREA_BYTES], old[AREA_BYTES], wanted[AREA_BYTES];
static uint8_t workspace[GP100_FLASH_SECTOR_SIZE];
static long s_cut = -1, s_operations, s_fails = -1;      /* s_fails: that one operation does nothing, the power stays */
static unsigned s_torn;

/* How much of an operation happens: all, none (the power is gone) or a part, in three patterns. */
static bool happens(size_t at, long now)
{
    if (now == s_fails) return false;
    if (s_cut < 0 || now < s_cut) return true;
    if (now > s_cut) return false;
    return s_torn == 0u ? false : s_torn == 1u ? at % 2u == 0u : at < 128u;
}
static bool read_flash(void *context, uint32_t address, uint8_t *data, size_t size)
{
    (void)context;
    assert(address >= AREA_BASE && address - AREA_BASE + size <= AREA_BYTES);
    memcpy(data, flash + (address - AREA_BASE), size);
    return true;
}
static bool erase(void *context, uint32_t address)
{
    const long now = s_operations++;
    (void)context;
    assert(address >= AREA_BASE && address - AREA_BASE < AREA_BYTES && address % GP100_FLASH_SECTOR_SIZE == 0u);
    for (size_t i = 0u; i < GP100_FLASH_SECTOR_SIZE; ++i) if (happens(i, now)) flash[address - AREA_BASE + i] = 0xffu;
    return now != s_fails && (s_cut < 0 || now < s_cut);
}
static bool program(void *context, uint32_t address, const uint8_t *data, size_t size)
{
    const long now = s_operations++;
    (void)context;
    assert(size == GP100_FLASH_PAGE_SIZE && address % GP100_FLASH_PAGE_SIZE == 0u);
    assert(address >= AREA_BASE && address - AREA_BASE + size <= AREA_BYTES);
    for (size_t i = 0u; i < size; ++i) if (happens(i, now)) flash[address - AREA_BASE + i] &= data[i];
    return now != s_fails && (s_cut < 0 || now < s_cut);
}
static const gp100_flash_update_hooks_t hooks = {NULL, read_flash, erase, program, GP100_SECTOR_JOURNAL_BASE};

static uint32_t slot_address(unsigned slot)
{
    uint32_t address;
    assert(gp100_cabinet_flash_offset(GP100_CABINET_FACTORY_COUNT + slot, &address));
    return address;
}
static bool save(unsigned slot, uint8_t seed)
{
    uint8_t record[GP100_CABINET_RECORD_SIZE];
    for (size_t i = 0u; i < sizeof(record); ++i) record[i] = (uint8_t)(seed + i * 7u + i / 251u);
    return gp100_flash_update(&hooks, workspace, sizeof(workspace), slot_address(slot), record, sizeof(record)) == GP100_FLASH_UPDATE_OK;
}
static void restart(void)
{
    s_cut = -1;
    (void)gp100_sector_journal_recover(&hooks, workspace);
}
/* Every sector of the cabinets is the old or the new one. Of the slot itself the two parts may differ: it is saved again. */
static void check(void)
{
    for (size_t at = 0u; at < GP100_SECTOR_JOURNAL_BASE - AREA_BASE; at += GP100_FLASH_SECTOR_SIZE)
        assert(memcmp(flash + at, old + at, GP100_FLASH_SECTOR_SIZE) == 0 || memcmp(flash + at, wanted + at, GP100_FLASH_SECTOR_SIZE) == 0);
}

int main(void)
{
    unsigned cuts = 0u;

    memset(flash, 0xff, sizeof(flash));
    for (unsigned slot = 0u; slot < GP100_CABINET_USER_COUNT; ++slot) assert(save(slot, (uint8_t)(slot * 11u + 1u)));
    /* Every place in the journal, so its own erase is among the cuts too. */
    for (unsigned round = 0u; round < 20u; ++round) {
        const unsigned slot = 1u + round % 5u;
        const uint8_t seed = (uint8_t)(100u + round);

        memcpy(before, flash, sizeof(flash));
        memcpy(old, flash, sizeof(flash));
        s_operations = 0;
        assert(save(slot, seed));
        const long operations = s_operations;
        memcpy(wanted, flash, sizeof(flash));
        for (s_torn = 0u; s_torn < 3u; ++s_torn) {
            for (long cut = 0; cut < operations; ++cut) {
                memcpy(flash, before, sizeof(flash));
                s_operations = 0;
                s_cut = cut;
                assert(!save(slot, seed) || cut == operations - 1 || memcmp(flash, wanted, GP100_SECTOR_JOURNAL_BASE - AREA_BASE) == 0);
                /* The power goes again while the start repairs it. */
                s_cut = (long)(cut % 19);
                s_operations = 0;
                (void)gp100_sector_journal_recover(&hooks, workspace);
                restart();
                check();
                /* Nothing is left open: a later change of the sector is not undone by the next start. */
                assert(!gp100_sector_journal_recover(&hooks, workspace));
                assert(save(slot, seed));
                assert(memcmp(flash, wanted, GP100_SECTOR_JOURNAL_BASE - AREA_BASE) == 0);
                ++cuts;
            }
        }
        memcpy(flash, wanted, sizeof(flash));
    }
    /* A flash operation that fails while the power stays: what is saved after it is still there after the next start. */
    memcpy(before, flash, sizeof(flash));
    for (s_fails = 0; s_fails < 60; ++s_fails) {
        uint8_t small[8] = {1, 2, 3, 4, 5, 6, 7, 8};
        const uint32_t behind = slot_address(0u) + 2u * GP100_FLASH_SECTOR_SIZE - 64u;     /* slot 1, in the second sector */

        memcpy(flash, before, sizeof(flash));
        s_operations = 0;
        const bool saved = save(0u, 77u);
        const long operations = s_operations;
        if (s_fails >= operations) assert(saved);
        const long fails = s_fails;
        s_fails = -1;
        small[0] = (uint8_t)fails;
        for (size_t i = 0u; i < sizeof(small); ++i) flash[behind - AREA_BASE + i] = small[i];       /* changed without the journal */
        memcpy(wanted, flash, sizeof(flash));
        restart();
        if (saved) assert(memcmp(flash, wanted, GP100_SECTOR_JOURNAL_BASE - AREA_BASE) == 0);
        s_fails = fails;
    }
    /* An older entry is still open and cannot be closed: the copy stays for the one that needs it. */
    for (size_t i = 0u; i < sizeof(workspace); ++i) workspace[i] = (uint8_t)i;
    uint32_t page;
    memset(flash, 0xff, sizeof(flash));
    s_fails = -1;
    assert(gp100_sector_journal_keep(&hooks, AREA_BASE, workspace, &page));
    for (size_t i = 0u; i < sizeof(workspace); ++i) workspace[i] = (uint8_t)(i * 3u + 1u);
    memcpy(wanted, workspace, sizeof(workspace));
    assert(gp100_sector_journal_keep(&hooks, AREA_BASE, workspace, &page));
    s_operations = 0;
    s_fails = 0;
    assert(gp100_sector_journal_recover(&hooks, workspace) && memcmp(flash, wanted, GP100_FLASH_SECTOR_SIZE) == 0);
    s_fails = -1;
    printf("%u power cuts\n", cuts);
    return 0;
}
