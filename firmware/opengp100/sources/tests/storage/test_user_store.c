#include "storage/user_store.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

/* A NOR flash that can lose power: operation number s_cut is torn, later ones do nothing. */
static uint8_t s_flash[GP100_USER_STORE_SECTORS * GP100_FLASH_SECTOR_SIZE];
static long s_cut = -1, s_operations;
static gp100_user_store_t s_store;

static size_t at(uint32_t address)
{
    assert(address >= GP100_USER_STORE_BASE && address < GP100_USER_STORE_END);
    return address - GP100_USER_STORE_BASE;
}

static size_t allowed(size_t size)
{
    const long now = s_operations++;
    return s_cut < 0 || now < s_cut ? size : now == s_cut ? size / 2u : 0u;
}

static bool erase(void *context, uint32_t address)
{
    (void)context;
    assert(address % GP100_FLASH_SECTOR_SIZE == 0u);
    memset(s_flash + at(address), 0xff, allowed(GP100_FLASH_SECTOR_SIZE));
    return true;
}

static bool program(void *context, uint32_t address, const uint8_t *data, size_t size)
{
    (void)context;
    assert(size == GP100_FLASH_PAGE_SIZE && address % GP100_FLASH_PAGE_SIZE == 0u);
    for (size_t i = 0u, n = allowed(size); i < n; ++i) s_flash[at(address) + i] &= data[i];
    return true;
}

static const gp100_flash_update_hooks_t s_hooks = {.erase_sector = erase, .program_page = program};

static uint8_t byte_of(uint32_t seed, uint32_t i)
{
    return (uint8_t)((seed * 2654435761u + i * 40503u) >> 11);
}

static uint32_t add(const char *name, uint8_t type, uint32_t seed, uint32_t length)
{
    uint8_t info[GP100_USER_STORE_INFO_BYTES] = {(uint8_t)seed, 7u};
    uint32_t id = 0u;
    uint8_t piece[224];

    if (!gp100_user_store_begin(&s_store, type, name, info, length)) return 0u;
    for (uint32_t i = 0u; i < length;) {
        const uint32_t n = length - i < sizeof(piece) ? length - i : (uint32_t)sizeof(piece);
        for (uint32_t j = 0u; j < n; ++j) piece[j] = byte_of(seed, i + j);
        if (!gp100_user_store_write(&s_store, piece, n)) return 0u;
        i += n;
    }
    return gp100_user_store_finish(&s_store, &id) ? id : 0u;
}

static bool holds(uint32_t id, uint32_t seed, uint32_t length)
{
    gp100_user_entry_t entry;
    uint8_t piece[333];
    uint32_t crc = 0u;

    if (!gp100_user_store_find(&s_store, id, &entry) || entry.length != length || entry.info[0] != (uint8_t)seed) return false;
    for (uint32_t i = 0u; i < length;) {
        const uint32_t n = length - i < sizeof(piece) ? length - i : (uint32_t)sizeof(piece);
        assert(gp100_user_store_read(&s_store, &entry, i, piece, n));
        for (uint32_t j = 0u; j < n; ++j) if (piece[j] != byte_of(seed, i + j)) return false;
        crc = gp100_user_store_crc(crc, piece, n);
        i += n;
    }
    assert(!gp100_user_store_read(&s_store, &entry, length, piece, 1u));
    return crc == entry.crc;
}

static void restart(void)
{
    gp100_user_store_init(&s_store, s_flash, &s_hooks);
}

static void blank(uint8_t value)
{
    memset(s_flash, value, sizeof(s_flash));
    s_cut = -1;
    restart();
}

static void test_store_and_restart(void)
{
    gp100_user_entry_t entry;

    blank(0xff);
    assert(s_store.count == 0u && s_store.free_sectors == GP100_USER_STORE_SECTORS);
    assert(gp100_user_store_crc(0u, (const uint8_t *)"123456789", 9u) == 0xcbf43926u);
    const uint32_t a = add("Loop 1", 1u, 11u, 4096u), b = add("A name that is much too long for it", 1u, 12u, 50001u), c = add("x", 9u, 13u, 1u);
    assert(a == 1u && b == 2u && c == 3u);
    for (int again = 0; again < 2; ++again, restart()) {
        assert(s_store.count == 3u && holds(a, 11u, 4096u) && holds(b, 12u, 50001u) && holds(c, 13u, 1u));
        assert(s_store.free_sectors == GP100_USER_STORE_SECTORS - 2u - 14u - 2u);
        assert(gp100_user_store_entry(&s_store, 1u, &entry) && strlen(entry.name) == 23u && entry.sectors == 13u);
        assert(gp100_user_store_entry(&s_store, 2u, &entry) && entry.type == 9u && !gp100_user_store_entry(&s_store, 3u, &entry));
    }
    /* Delete the middle one; a number is not used again while a newer one is there. */
    assert(gp100_user_store_delete(&s_store, b) && !gp100_user_store_delete(&s_store, b));
    restart();
    assert(s_store.count == 2u && holds(a, 11u, 4096u) && holds(c, 13u, 1u) && add("Loop 4", 1u, 14u, 5000u) == 4u);
}

static void test_full_and_scattered(void)
{
    uint32_t ids[40];
    const uint32_t length = 20u * GP100_FLASH_SECTOR_SIZE;

    blank(0x00);            /* leftovers of another firmware: every sector must be erased first */
    for (unsigned i = 0u; i < 40u; ++i) assert((ids[i] = add("L", 1u, i, length)) != 0u);
    assert(s_store.free_sectors == GP100_USER_STORE_SECTORS - 40u * 21u);
    /* Every second one goes: what fits is counted in sectors, wherever they are. */
    for (unsigned i = 0u; i < 40u; i += 2u) assert(gp100_user_store_delete(&s_store, ids[i]));
    const uint32_t room = (s_store.free_sectors - 1u) * GP100_FLASH_SECTOR_SIZE;
    assert(!gp100_user_store_fits(&s_store, room + 1u) && !gp100_user_store_fits(&s_store, UINT32_MAX) && !gp100_user_store_fits(&s_store, 0u));
    assert(add("big", 1u, 77u, room + 1u) == 0u);
    const uint32_t big = add("big", 1u, 77u, room);
    assert(big != 0u && s_store.free_sectors == 0u && add("no", 1u, 1u, 1u) == 0u);
    restart();
    assert(s_store.count == 21u && s_store.free_sectors == 0u && holds(big, 77u, room));
    for (unsigned i = 1u; i < 40u; i += 2u) assert(holds(ids[i], i, length));
    /* No more than the directory holds. */
    blank(0xff);
    for (unsigned i = 0u; i < GP100_USER_STORE_ENTRIES; ++i) assert(add("s", 1u, i, 10u) != 0u);
    assert(add("s", 1u, 1u, 10u) == 0u);
}

/* Power lost at every single flash operation of a save and of a delete: what was there stays, the new one is whole or not there. */
static void test_power_loss(void)
{
    static uint8_t before[sizeof(s_flash)];
    bool finished = false;

    blank(0x5a);
    const uint32_t a = add("a", 1u, 21u, 9000u), b = add("b", 200u, 22u, 4096u), c = add("c", 1u, 23u, 30000u);
    memcpy(before, s_flash, sizeof(before));
    for (long cut = 0; !finished; ++cut) {
        memcpy(s_flash, before, sizeof(before));
        s_cut = -1;
        restart();
        s_operations = 0;
        s_cut = cut;
        const uint32_t d = add("d", 1u, 24u, 10000u);
        finished = s_operations <= cut;
        s_cut = -1;
        restart();
        assert(holds(a, 21u, 9000u) && holds(b, 22u, 4096u) && holds(c, 23u, 30000u));
        assert(s_store.count == 3u || (s_store.count == 4u && holds(4u, 24u, 10000u)));
        assert(!finished || d == 4u);
        assert(d == 0u || s_store.count == 4u);     /* never "saved" without being there */
        assert(add("e", 1u, 25u, 12000u) != 0u);    /* and it goes on */
    }
    for (long cut = 0; cut < 2; ++cut) {
        memcpy(s_flash, before, sizeof(before));
        restart();
        s_operations = 0;
        s_cut = cut;
        (void)gp100_user_store_delete(&s_store, c);
        s_cut = -1;
        restart();
        assert(holds(a, 21u, 9000u) && holds(b, 22u, 4096u) && (s_store.count == 2u || holds(c, 23u, 30000u)));
    }
}

static void test_damage(void)
{
    gp100_user_entry_t entry;

    srand(5);
    blank(0xff);
    const uint32_t a = add("a", 1u, 31u, 20000u);
    (void)add("b", 1u, 32u, 20000u);
    assert(gp100_user_store_find(&s_store, a, &entry));
    uint8_t *const head = s_flash + (size_t)entry.head * GP100_FLASH_SECTOR_SIZE;
    /* One wrong bit anywhere in the head or its list: not an entry, and the other one is not touched. */
    for (size_t i = 0u; i < 256u + 2u * entry.sectors; ++i) {
        head[i] ^= (uint8_t)(1u << (rand() % 8));
        restart();
        assert(s_store.count == 1u || (i >= 256u && s_store.count == 1u));
        blank(0xff);
        (void)add("a", 1u, 31u, 20000u);
        (void)add("b", 1u, 32u, 20000u);
    }
    /* Two heads that name the same sectors: only one counts, and nothing is counted twice. */
    memcpy(s_flash, head, GP100_FLASH_SECTOR_SIZE);
    restart();
    assert(s_store.count == 2u && s_store.free_sectors == GP100_USER_STORE_SECTORS - 12u);
    /* Noise everywhere. */
    for (size_t i = 0u; i < sizeof(s_flash); ++i) s_flash[i] = (uint8_t)rand();
    restart();
    assert(s_store.count == 0u && add("new", 1u, 40u, 100000u) == 1u);
    restart();
    assert(holds(1u, 40u, 100000u));
}

static void test_misuse(void)
{
    const uint8_t info[GP100_USER_STORE_INFO_BYTES] = {0};
    const uint8_t data[10] = {0};

    blank(0xff);
    assert(!gp100_user_store_write(&s_store, data, 1u) && !gp100_user_store_finish(&s_store, NULL));
    assert(gp100_user_store_begin(&s_store, 1u, "n", info, 10u) && !gp100_user_store_begin(&s_store, 1u, "n", info, 10u));
    assert(!gp100_user_store_delete(&s_store, 1u));
    assert(gp100_user_store_write(&s_store, data, 9u) && !gp100_user_store_finish(&s_store, NULL) && !s_store.writing);
    assert(gp100_user_store_begin(&s_store, 1u, "n", info, 5u) && !gp100_user_store_write(&s_store, data, 6u) && !s_store.writing);
    assert(s_store.count == 0u && s_store.free_sectors == GP100_USER_STORE_SECTORS);
    gp100_user_store_init(&s_store, NULL, NULL);
    assert(!gp100_user_store_begin(&s_store, 1u, "n", info, 10u) && s_store.count == 0u);
}

int main(void)
{
    test_store_and_restart();
    test_full_and_scattered();
    test_power_loss();
    test_damage();
    test_misuse();
    return 0;
}
