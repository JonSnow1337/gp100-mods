#include "sector_journal.h"

#include "preset_record.h"

#include <string.h>

enum { kTarget = 4, kDataCrc = 8, kHeadCrc = 12, kOpen = 16, kHeadBytes = 20 };
#define JOURNAL_MAGIC UINT32_C(0x314a474f)      /* "OGJ1" */

static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void put32(uint8_t *p, uint32_t v) { for (unsigned i = 0u; i < 4u; ++i) p[i] = (uint8_t)(v >> (8u * i)); }

static uint32_t page_address(const gp100_flash_update_hooks_t *hooks, size_t page)
{
    return hooks->journal + GP100_FLASH_SECTOR_SIZE + (uint32_t)(page * GP100_FLASH_PAGE_SIZE);
}

static bool is_erased(const gp100_flash_update_hooks_t *hooks, uint32_t address, size_t pages)
{
    uint8_t bytes[GP100_FLASH_PAGE_SIZE];

    for (size_t page = 0u; page < pages; ++page) {
        if (!hooks->read(hooks->context, address + (uint32_t)(page * GP100_FLASH_PAGE_SIZE), bytes, sizeof(bytes)) ||
            !gp100_flash_bytes_are_erased(bytes, sizeof(bytes))) {
            return false;
        }
    }
    return true;
}

/* Into erased flash, and read back. */
static bool write_sector(const gp100_flash_update_hooks_t *hooks, uint32_t address, const uint8_t *data)
{
    uint8_t bytes[GP100_FLASH_PAGE_SIZE];

    for (size_t at = 0u; at < GP100_FLASH_SECTOR_SIZE; at += GP100_FLASH_PAGE_SIZE) {
        if ((!gp100_flash_bytes_are_erased(data + at, GP100_FLASH_PAGE_SIZE) &&
             !hooks->program_page(hooks->context, address + (uint32_t)at, data + at, GP100_FLASH_PAGE_SIZE)) ||
            !hooks->read(hooks->context, address + (uint32_t)at, bytes, sizeof(bytes)) ||
            memcmp(bytes, data + at, sizeof(bytes)) != 0) {
            return false;
        }
    }
    return true;
}

bool gp100_sector_journal_keep(const gp100_flash_update_hooks_t *hooks, uint32_t target, const uint8_t *data, uint32_t *page)
{
    uint8_t bytes[GP100_FLASH_PAGE_SIZE];
    uint8_t stored[kHeadBytes];
    size_t free = 0u;

    /* The copy goes first: a page of an earlier write that a cut-off erase makes look open again then no longer fits to it. */
    if (!is_erased(hooks, hooks->journal, GP100_FLASH_PAGES_PER_SECTOR) && !hooks->erase_sector(hooks->context, hooks->journal)) {
        return false;
    }
    while (free < GP100_FLASH_PAGES_PER_SECTOR && !is_erased(hooks, page_address(hooks, free), 1u)) {
        ++free;
    }
    if (free == GP100_FLASH_PAGES_PER_SECTOR) {
        free = 0u;
        if (!hooks->erase_sector(hooks->context, page_address(hooks, 0u))) {
            return false;
        }
    }
    if (!write_sector(hooks, hooks->journal, data)) {
        return false;
    }
    memset(bytes, 0xff, sizeof(bytes));
    put32(bytes, JOURNAL_MAGIC);
    put32(bytes + kTarget, target);
    put32(bytes + kDataCrc, gp100_crc32(data, GP100_FLASH_SECTOR_SIZE));
    put32(bytes + kHeadCrc, gp100_crc32(bytes, kHeadCrc));
    *page = page_address(hooks, free);
    return hooks->program_page(hooks->context, *page, bytes, sizeof(bytes)) &&
           hooks->read(hooks->context, *page, stored, sizeof(stored)) && memcmp(stored, bytes, sizeof(stored)) == 0;
}

static bool mark_closed(const gp100_flash_update_hooks_t *hooks, uint32_t page)
{
    uint8_t bytes[GP100_FLASH_PAGE_SIZE];
    uint8_t stored[kHeadBytes];

    memset(bytes, 0xff, sizeof(bytes));
    put32(bytes + kOpen, 0u);
    (void)hooks->program_page(hooks->context, page, bytes, sizeof(bytes));
    return hooks->read(hooks->context, page, stored, sizeof(stored)) && get32(stored + kOpen) != UINT32_MAX;
}

bool gp100_sector_journal_done(const gp100_flash_update_hooks_t *hooks, uint32_t page)
{
    if (mark_closed(hooks, page)) {
        return true;
    }
    /* Without the copy the page means nothing either. */
    return hooks->erase_sector(hooks->context, hooks->journal) && is_erased(hooks, hooks->journal, GP100_FLASH_PAGES_PER_SECTOR);
}

bool gp100_sector_journal_recover(const gp100_flash_update_hooks_t *hooks, uint8_t *workspace)
{
    uint8_t head[kHeadBytes];
    bool finished = false;

    if (hooks->journal == 0u) {
        return false;
    }
    for (size_t i = 0u; i < GP100_FLASH_PAGES_PER_SECTOR; ++i) {
        const uint32_t page = page_address(hooks, i);

        if (!hooks->read(hooks->context, page, head, sizeof(head)) || get32(head) != JOURNAL_MAGIC ||
            get32(head + kHeadCrc) != gp100_crc32(head, kHeadCrc) || get32(head + kOpen) != UINT32_MAX) {
            continue;
        }
        const uint32_t target = get32(head + kTarget);

        if (target % GP100_FLASH_SECTOR_SIZE == 0u && (target < hooks->journal || target - hooks->journal >= GP100_SECTOR_JOURNAL_BYTES) &&
            hooks->read(hooks->context, hooks->journal, workspace, GP100_FLASH_SECTOR_SIZE) &&
            gp100_crc32(workspace, GP100_FLASH_SECTOR_SIZE) == get32(head + kDataCrc)) {
            if (!hooks->erase_sector(hooks->context, target) || !write_sector(hooks, target, workspace)) {
                return false;       /* it stays open for the next start */
            }
            finished = true;
            (void)gp100_sector_journal_done(hooks, page);
        } else {
            (void)mark_closed(hooks, page);     /* the copy stays: it may belong to another page */
        }
    }
    return finished;
}
