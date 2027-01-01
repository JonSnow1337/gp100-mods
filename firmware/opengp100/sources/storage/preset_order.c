#include "preset_order.h"

#include "flash_commit.h"

#include <string.h>

#define PRESET_ORDER_TAG UINT32_C(0x3152474f) /* OGR1 */
#define PRESET_ORDER_LONG_TAG UINT32_C(0x3252474f) /* OGR2 */
#define PRESET_ORDER_SCENES_TAG UINT32_C(0x3352474f) /* OGR3: the whole gp100_preset_order_t */

_Static_assert(sizeof(gp100_preset_order_t) <= GP100_FLASH_PAGE_SIZE,
               "The preset order must fit in one flash page");
_Static_assert(sizeof(gp100_preset_order_t) == GP100_USER_PRESETS + GP100_SCENE_MARK_BYTES,
               "OGR3 is the order and then the marks");

uint16_t gp100_preset_order_position(const gp100_preset_order_t *order,
                                    uint16_t slot)
{
    for (uint16_t position = 0u; position < GP100_USER_PRESETS; ++position) {
        if (order->slots[position] == slot) {
            return position;
        }
    }
    return GP100_USER_PRESETS;
}

uint16_t gp100_preset_order_move_position(uint16_t position, uint16_t from,
                                         uint16_t to)
{
    if (position == from) {
        return to;
    }
    if (from < position && position <= to) {
        return (uint16_t)(position - 1u);
    }
    if (to <= position && position < from) {
        return (uint16_t)(position + 1u);
    }
    return position;
}

bool gp100_preset_order_move(gp100_preset_order_t *order, uint16_t from,
                             uint16_t to)
{
    if (order == NULL || from >= GP100_USER_PRESETS ||
        to >= GP100_USER_PRESETS) {
        return false;
    }
    const gp100_preset_order_t before = *order;
    for (uint16_t position = 0u; position < GP100_USER_PRESETS; ++position) {
        order->slots[gp100_preset_order_move_position(position, from, to)] =
            before.slots[position];
    }
    return true;
}

static bool marked(const uint8_t *marks, uint16_t index)
{
    return (marks[index / 8u] >> (index % 8u) & 1u) != 0u;
}

static void mark(uint8_t *marks, uint16_t index)
{
    marks[index / 8u] |= (uint8_t)(1u << (index % 8u));
}

void gp100_preset_order_song(const gp100_preset_order_t *order, uint16_t position, uint16_t *first, uint16_t *count)
{
    uint16_t start = position;
    /* Back to a preset without a mark, then forward in songs of at most GP100_SONG_SCENES. */
    while (start > 0u && marked(order->scenes, order->slots[start])) {
        --start;
    }
    start = (uint16_t)(position - (position - start) % GP100_SONG_SCENES);
    uint16_t n = 1u;
    while (n < GP100_SONG_SCENES && start + n < GP100_USER_PRESETS && marked(order->scenes, order->slots[start + n])) {
        ++n;
    }
    *first = start;
    *count = n;
}

void gp100_preset_order_scene_marks(const gp100_preset_order_t *order, uint8_t marks[GP100_SCENE_MARK_BYTES])
{
    memset(marks, 0, GP100_SCENE_MARK_BYTES);
    for (uint16_t position = 0u, first, count; position < GP100_USER_PRESETS; position = (uint16_t)(first + count)) {
        gp100_preset_order_song(order, position, &first, &count);
        for (uint16_t i = 1u; i < count; ++i) {
            mark(marks, (uint16_t)(first + i));
        }
    }
}

void gp100_preset_order_set_scene_marks(gp100_preset_order_t *order, const uint8_t marks[GP100_SCENE_MARK_BYTES])
{
    uint8_t clean[GP100_SCENE_MARK_BYTES];
    for (unsigned pass = 0u; pass < 2u; ++pass) {       /* the second time without the marks that do not count */
        const uint8_t *from = pass == 0u ? marks : clean;
        uint8_t scenes[GP100_SCENE_MARK_BYTES] = {0};
        for (uint16_t position = 0u; position < GP100_USER_PRESETS; ++position) {
            if (marked(from, position)) {
                mark(scenes, order->slots[position]);
            }
        }
        memcpy(order->scenes, scenes, sizeof(scenes));
        gp100_preset_order_scene_marks(order, clean);
    }
}

bool gp100_preset_order_move_song(gp100_preset_order_t *order, uint16_t from, uint16_t to, uint16_t *landed)
{
    uint16_t first, count, other, others;
    uint8_t marks[GP100_SCENE_MARK_BYTES], moved[GP100_SCENE_MARK_BYTES] = {0};

    if (order == NULL || landed == NULL || from >= GP100_USER_PRESETS || to >= GP100_USER_PRESETS) {
        return false;
    }
    gp100_preset_order_scene_marks(order, marks);
    gp100_preset_order_song(order, from, &first, &count);
    if (to >= first && to < first + count) {
        (void)gp100_preset_order_move(order, from, to);
        gp100_preset_order_set_scene_marks(order, marks);      /* the places in the song stay what they are */
        *landed = to;
        return true;
    }
    const uint16_t many = from == first ? count : 1u;
    gp100_preset_order_song(order, to, &other, &others);
    const bool down = to > from;
    /* The place of the first one that moves: after the song that is there, or before it. */
    const uint16_t start = down ? (uint16_t)(other + others - many) : other;
    const gp100_preset_order_t before = *order;
    uint16_t source = 0u;
    for (uint16_t position = 0u; position < GP100_USER_PRESETS; ++position) {
        uint16_t old;
        if (position >= start && position < start + many) {
            old = (uint16_t)(from + position - start);
        } else {
            if (source == from) {
                source = (uint16_t)(source + many);
            }
            old = source++;
        }
        order->slots[position] = before.slots[old];
        if (marked(marks, old) && old != from) {
            mark(moved, position);
        }
    }
    gp100_preset_order_set_scene_marks(order, moved);
    *landed = start;
    return true;
}

static bool valid_order(const uint8_t *slots, size_t count)
{
    bool seen[GP100_USER_PRESETS] = {false};
    for (size_t i = 0u; i < count; ++i) {
        const uint8_t slot = slots[i];
        if (slot >= count || seen[slot]) {
            return false;
        }
        seen[slot] = true;
    }
    return true;
}

static const uint8_t *latest_order(const uint8_t *region, uint32_t *generation, size_t *count)
{
    static const struct { uint32_t tag; size_t count; } formats[] = {
        {PRESET_ORDER_TAG, GP100_LEGACY_PRESETS}, {PRESET_ORDER_LONG_TAG, GP100_USER_PRESETS},
        {PRESET_ORDER_SCENES_TAG, sizeof(gp100_preset_order_t)}
    };
    const uint8_t *latest = NULL;
    for (size_t offset = 0u; offset < GP100_PRESET_ORDER_BYTES;
         offset += GP100_FLASH_SECTOR_SIZE) {
        const uint8_t *candidate = region + offset;
        for (size_t i = 0u; i < sizeof(formats) / sizeof(formats[0]); ++i) {
            uint32_t sequence;
            if (gp100_flash_commit_read(candidate, formats[i].count,
                                        formats[i].tag, &sequence) &&
                valid_order(candidate, formats[i].count > GP100_USER_PRESETS ? GP100_USER_PRESETS : formats[i].count) &&
                (latest == NULL || gp100_flash_generation_newer(sequence, *generation))) {
                latest = candidate;
                *generation = sequence;
                *count = formats[i].count;
            }
        }
    }
    return latest;
}

void gp100_preset_order_load(const uint8_t *region, gp100_preset_order_t *order)
{
    uint32_t generation;
    size_t count = 0u;
    const uint8_t *latest = region == NULL ? NULL : latest_order(region, &generation, &count);
    for (size_t i = 0u; i < GP100_USER_PRESETS; ++i) {
        order->slots[i] = latest != NULL && i < count ? latest[i] : (uint8_t)i;
    }
    memset(order->scenes, 0, sizeof(order->scenes));
    if (latest != NULL && count == sizeof(*order)) {
        memcpy(order->scenes, latest + GP100_USER_PRESETS, sizeof(order->scenes));
    }
}

bool gp100_preset_order_save(const uint8_t *region,
                             const gp100_flash_update_hooks_t *hooks,
                             const gp100_preset_order_t *order)
{
    if (region == NULL || hooks == NULL || hooks->read == NULL ||
        hooks->erase_sector == NULL || hooks->program_page == NULL ||
        order == NULL || !valid_order(order->slots, GP100_USER_PRESETS)) {
        return false;
    }
    gp100_preset_order_t stored;
    gp100_preset_order_load(region, &stored);
    uint32_t generation = 0u;
    size_t count = 0u;
    const uint8_t *latest = latest_order(region, &generation, &count);
    if (latest != NULL && memcmp(&stored, order, sizeof(stored)) == 0) {
        return true;
    }
    uint32_t tag = PRESET_ORDER_SCENES_TAG;
    static const uint8_t no_scenes[GP100_SCENE_MARK_BYTES] = {0};
    count = sizeof(*order);
    if (memcmp(order->scenes, no_scenes, sizeof(no_scenes)) == 0) {
        tag = PRESET_ORDER_LONG_TAG;
        count = GP100_USER_PRESETS;
        while (count > GP100_LEGACY_PRESETS && order->slots[count - 1u] == count - 1u) {
            --count;
        }
        if (count == GP100_LEGACY_PRESETS) {
            tag = PRESET_ORDER_TAG;
        } else {
            count = GP100_USER_PRESETS;
        }
    }
    const uint32_t offset = latest == region ? GP100_FLASH_SECTOR_SIZE : 0u;
    const uint32_t address = GP100_PRESET_ORDER_BASE + offset;
    if (!gp100_flash_bytes_are_erased(region + offset, GP100_FLASH_SECTOR_SIZE) &&
        !hooks->erase_sector(hooks->context, address)) {
        return false;
    }
    return gp100_flash_commit_write(hooks, address, (const uint8_t *)order, count, tag, generation + 1u);
}
