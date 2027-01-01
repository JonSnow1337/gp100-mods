#include "user_store.h"

#include <string.h>

enum { kMagic = 0, kLayout = 4, kType = 5, kSectors = 6, kLength = 8, kCrc = 12, kListCrc = 16, kId = 20, kName = 24, kInfo = 48,
       kHeadCrc = 252, kList = 256 };

static const uint8_t s_magic[4] = {'O', 'G', 'S', 'T'};

_Static_assert(kName + GP100_USER_STORE_NAME_BYTES == kInfo && kInfo + GP100_USER_STORE_INFO_BYTES <= kHeadCrc, "The head's fields overlap");
_Static_assert(kList + 2u * GP100_USER_STORE_SECTORS <= GP100_FLASH_SECTOR_SIZE, "The sector list must fit in the head sector");

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) | (uint32_t)get16(p + 2) << 16; }
static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }

uint32_t gp100_user_store_crc(uint32_t crc, const uint8_t *data, size_t size)
{
    /* Half a byte at a time: small, and fast enough next to the flash. */
    static const uint32_t table[16] = {
        0x00000000u, 0x1db71064u, 0x3b6e20c8u, 0x26d930acu, 0x76dc4190u, 0x6b6b51f4u, 0x4db26158u, 0x5005713cu,
        0xedb88320u, 0xf00f9344u, 0xd6d6a3e8u, 0xcb61b38cu, 0x9b64c2b0u, 0x86d3d2d4u, 0xa00ae278u, 0xbdbdf21cu};
    crc = ~crc;
    for (size_t i = 0u; i < size; ++i) {
        crc ^= data[i];
        crc = crc >> 4 ^ table[crc & 15u];
        crc = crc >> 4 ^ table[crc & 15u];
    }
    return ~crc;
}

static uint32_t sectors_for(uint32_t length)
{
    return length / GP100_FLASH_SECTOR_SIZE + (length % GP100_FLASH_SECTOR_SIZE != 0u ? 1u : 0u);
}

static const uint8_t *sector_at(const gp100_user_store_t *store, size_t sector)
{
    return store->flash + sector * GP100_FLASH_SECTOR_SIZE;
}

static bool is_used(const gp100_user_store_t *store, size_t sector)
{
    return (store->used[sector / 8u] >> (sector % 8u) & 1u) != 0u;
}

static void set_used(gp100_user_store_t *store, size_t sector, bool used)
{
    const uint8_t bit = (uint8_t)(1u << (sector % 8u));

    if (is_used(store, sector) == used) {
        return;
    }
    store->used[sector / 8u] ^= bit;
    store->free_sectors = (uint16_t)(used ? store->free_sectors - 1u : store->free_sectors + 1u);
}

static bool read_head(const gp100_user_store_t *store, size_t sector, gp100_user_entry_t *entry)
{
    const uint8_t *head = sector_at(store, sector);

    if (memcmp(head, s_magic, sizeof(s_magic)) != 0 || head[kLayout] != GP100_USER_STORE_LAYOUT ||
        gp100_user_store_crc(0u, head, kHeadCrc) != get32(head + kHeadCrc)) {
        return false;
    }
    entry->head = (uint16_t)sector;
    entry->type = head[kType];
    entry->sectors = get16(head + kSectors);
    entry->length = get32(head + kLength);
    entry->crc = get32(head + kCrc);
    entry->id = get32(head + kId);
    memcpy(entry->name, head + kName, sizeof(entry->name));
    entry->name[sizeof(entry->name) - 1u] = '\0';
    memcpy(entry->info, head + kInfo, sizeof(entry->info));
    return entry->length != 0u && entry->sectors < GP100_USER_STORE_SECTORS && entry->sectors == sectors_for(entry->length) &&
           gp100_user_store_crc(0u, head + kList, 2u * (size_t)entry->sectors) == get32(head + kListCrc);
}

/* Takes the entry's sectors; false (and nothing taken) if one is outside, named twice or belongs to another entry. */
static bool claim(gp100_user_store_t *store, const gp100_user_entry_t *entry)
{
    const uint8_t *list = sector_at(store, entry->head) + kList;
    size_t done = 0u;

    if (is_used(store, entry->head)) {
        return false;
    }
    set_used(store, entry->head, true);
    for (; done < entry->sectors; ++done) {
        const uint16_t sector = get16(list + 2u * done);
        if (sector >= GP100_USER_STORE_SECTORS || is_used(store, sector)) {
            break;
        }
        set_used(store, sector, true);
    }
    if (done == entry->sectors) {
        return true;
    }
    while (done != 0u) {
        set_used(store, get16(list + 2u * --done), false);
    }
    set_used(store, entry->head, false);
    return false;
}

static void release(gp100_user_store_t *store, const gp100_user_entry_t *entry)
{
    const uint8_t *list = sector_at(store, entry->head) + kList;

    for (size_t i = 0u; i < entry->sectors; ++i) {
        set_used(store, get16(list + 2u * i), false);
    }
    set_used(store, entry->head, false);
}

void gp100_user_store_init(gp100_user_store_t *store, const uint8_t *flash, const gp100_flash_update_hooks_t *hooks)
{
    gp100_user_entry_t entry;
    uint32_t ids[GP100_USER_STORE_ENTRIES];

    memset(store, 0, sizeof(*store));
    store->flash = flash;
    store->hooks = hooks;
    store->free_sectors = (uint16_t)GP100_USER_STORE_SECTORS;
    store->next_id = 1u;
    if (flash == NULL) {
        store->free_sectors = 0u;
        return;
    }
    for (size_t sector = 0u; sector < GP100_USER_STORE_SECTORS; ++sector) {
        size_t at;

        if (!read_head(store, sector, &entry) || store->count >= GP100_USER_STORE_ENTRIES || !claim(store, &entry)) {
            continue;
        }
        for (at = store->count; at != 0u && ids[at - 1u] > entry.id; --at) {
            ids[at] = ids[at - 1u];
            store->heads[at] = store->heads[at - 1u];
        }
        ids[at] = entry.id;
        store->heads[at] = (uint16_t)sector;
        ++store->count;
        if (entry.id >= store->next_id) {
            store->next_id = entry.id + 1u;
        }
    }
}

bool gp100_user_store_entry(const gp100_user_store_t *store, size_t index, gp100_user_entry_t *entry)
{
    return index < store->count && read_head(store, store->heads[index], entry);
}

bool gp100_user_store_find(const gp100_user_store_t *store, uint32_t id, gp100_user_entry_t *entry)
{
    for (size_t i = 0u; i < store->count; ++i) {
        if (gp100_user_store_entry(store, i, entry) && entry->id == id) {
            return true;
        }
    }
    return false;
}

bool gp100_user_store_read(const gp100_user_store_t *store, const gp100_user_entry_t *entry, uint32_t offset, uint8_t *data, size_t size)
{
    const uint8_t *list = sector_at(store, entry->head) + kList;

    if (offset > entry->length || size > entry->length - offset) {
        return false;
    }
    while (size != 0u) {
        const uint16_t sector = get16(list + 2u * (offset / GP100_FLASH_SECTOR_SIZE));
        const size_t at = offset % GP100_FLASH_SECTOR_SIZE;
        const size_t part = size < GP100_FLASH_SECTOR_SIZE - at ? size : GP100_FLASH_SECTOR_SIZE - at;

        if (sector >= GP100_USER_STORE_SECTORS) {
            return false;
        }
        memcpy(data, sector_at(store, sector) + at, part);
        offset += (uint32_t)part;
        data += part;
        size -= part;
    }
    return true;
}

bool gp100_user_store_fits(const gp100_user_store_t *store, uint32_t length)
{
    return length != 0u && store->count < GP100_USER_STORE_ENTRIES && sectors_for(length) < store->free_sectors;
}

static bool program(gp100_user_store_t *store, size_t sector, size_t first_page, size_t end_page)
{
    const uint32_t address = GP100_USER_STORE_BASE + (uint32_t)(sector * GP100_FLASH_SECTOR_SIZE);

    for (size_t page = first_page; page < end_page; ++page) {
        const size_t at = page * GP100_FLASH_PAGE_SIZE;
        if (!gp100_flash_bytes_are_erased(store->sector + at, GP100_FLASH_PAGE_SIZE) &&
            !store->hooks->program_page(store->hooks->context, address + (uint32_t)at, store->sector + at, GP100_FLASH_PAGE_SIZE)) {
            return false;
        }
    }
    return memcmp(sector_at(store, sector) + first_page * GP100_FLASH_PAGE_SIZE, store->sector + first_page * GP100_FLASH_PAGE_SIZE,
                  (end_page - first_page) * GP100_FLASH_PAGE_SIZE) == 0;
}

static bool erase(gp100_user_store_t *store, size_t sector)
{
    return gp100_flash_bytes_are_erased(sector_at(store, sector), GP100_FLASH_SECTOR_SIZE) ||
           (store->hooks->erase_sector(store->hooks->context, GP100_USER_STORE_BASE + (uint32_t)(sector * GP100_FLASH_SECTOR_SIZE)) &&
            gp100_flash_bytes_are_erased(sector_at(store, sector), GP100_FLASH_SECTOR_SIZE));
}

bool gp100_user_store_begin(gp100_user_store_t *store, uint8_t type, const char *name, const uint8_t info[GP100_USER_STORE_INFO_BYTES],
                            uint32_t length)
{
    size_t sector = GP100_USER_STORE_SECTORS;
    size_t found = 0u;

    if (store->writing || store->hooks == NULL || store->hooks->erase_sector == NULL || store->hooks->program_page == NULL ||
        !gp100_user_store_fits(store, length)) {
        return false;
    }
    memset(&store->next, 0, sizeof(store->next));
    store->next.type = type;
    store->next.length = length;
    store->next.sectors = (uint16_t)sectors_for(length);
    store->next.id = store->next_id;
    for (size_t i = 0u; i + 1u < sizeof(store->next.name) && name[i] != '\0'; ++i) {
        store->next.name[i] = name[i];
    }
    memcpy(store->next.info, info, sizeof(store->next.info));
    /* The head, then the data, from the top down. */
    while (found <= store->next.sectors) {
        do {
            --sector;       /* fits: there are enough free ones */
        } while (is_used(store, sector));
        if (found == 0u) {
            store->next.head = (uint16_t)sector;
        } else {
            store->list[found - 1u] = (uint16_t)sector;
        }
        ++found;
    }
    store->written = 0u;
    store->crc = 0u;
    store->writing = true;
    memset(store->sector, 0xff, sizeof(store->sector));
    return true;
}

static bool flush(gp100_user_store_t *store, size_t index)
{
    const size_t sector = store->list[index];

    if (!erase(store, sector) || !program(store, sector, 0u, GP100_FLASH_PAGES_PER_SECTOR)) {
        store->writing = false;
        return false;
    }
    memset(store->sector, 0xff, sizeof(store->sector));
    return true;
}

bool gp100_user_store_write(gp100_user_store_t *store, const uint8_t *data, size_t size)
{
    if (!store->writing) {
        return false;
    }
    if (size > store->next.length - store->written) {
        store->writing = false;
        return false;
    }
    store->crc = gp100_user_store_crc(store->crc, data, size);
    while (size != 0u) {
        const size_t at = store->written % GP100_FLASH_SECTOR_SIZE;
        const size_t part = size < GP100_FLASH_SECTOR_SIZE - at ? size : GP100_FLASH_SECTOR_SIZE - at;

        memcpy(store->sector + at, data, part);
        store->written += (uint32_t)part;
        data += part;
        size -= part;
        if (at + part == GP100_FLASH_SECTOR_SIZE && !flush(store, store->written / GP100_FLASH_SECTOR_SIZE - 1u)) {
            return false;
        }
    }
    return true;
}

bool gp100_user_store_finish(gp100_user_store_t *store, uint32_t *id)
{
    gp100_user_entry_t entry;
    uint8_t *head = store->sector;

    if (!store->writing) {
        return false;
    }
    if (store->written != store->next.length ||
        (store->written % GP100_FLASH_SECTOR_SIZE != 0u && !flush(store, store->next.sectors - 1u))) {
        store->writing = false;
        return false;
    }
    store->writing = false;
    memset(head, 0xff, GP100_FLASH_SECTOR_SIZE);
    for (size_t i = 0u; i < store->next.sectors; ++i) {
        put16(head + kList + 2u * i, store->list[i]);
    }
    memcpy(head, s_magic, sizeof(s_magic));
    head[kLayout] = GP100_USER_STORE_LAYOUT;
    head[kType] = store->next.type;
    put16(head + kSectors, store->next.sectors);
    put32(head + kLength, store->next.length);
    put32(head + kCrc, store->crc);
    put32(head + kListCrc, gp100_user_store_crc(0u, head + kList, 2u * (size_t)store->next.sectors));
    put32(head + kId, store->next.id);
    memcpy(head + kName, store->next.name, sizeof(store->next.name));
    memcpy(head + kInfo, store->next.info, sizeof(store->next.info));
    put32(head + kHeadCrc, gp100_user_store_crc(0u, head, kHeadCrc));
    if (!erase(store, store->next.head) || !program(store, store->next.head, 1u, GP100_FLASH_PAGES_PER_SECTOR) ||
        !program(store, store->next.head, 0u, 1u) || !read_head(store, store->next.head, &entry) || !claim(store, &entry)) {
        return false;
    }
    store->heads[store->count++] = entry.head;
    ++store->next_id;
    ++store->changes;
    if (id != NULL) {
        *id = entry.id;
    }
    return true;
}

void gp100_user_store_cancel(gp100_user_store_t *store)
{
    store->writing = false;
}

bool gp100_user_store_delete(gp100_user_store_t *store, uint32_t id)
{
    gp100_user_entry_t entry;

    if (store->writing || store->hooks == NULL || store->hooks->erase_sector == NULL) {
        return false;
    }
    for (size_t i = 0u; i < store->count; ++i) {
        if (!gp100_user_store_entry(store, i, &entry) || entry.id != id) {
            continue;
        }
        release(store, &entry);         /* reads the list: before the erase */
        if (!erase(store, entry.head)) {
            if (read_head(store, entry.head, &entry)) {     /* still there */
                (void)claim(store, &entry);
                return false;
            }
        }
        for (size_t j = i + 1u; j < store->count; ++j) {
            store->heads[j - 1u] = store->heads[j];
        }
        --store->count;
        ++store->changes;
        return true;
    }
    return false;
}
