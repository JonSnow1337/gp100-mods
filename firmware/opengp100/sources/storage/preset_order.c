#include "preset_order.h"

#include "flash_commit.h"

#include <string.h>

#define PRESET_ORDER_TAG UINT32_C(0x3152474f) /* OGR1 */
#define PRESET_ORDER_LONG_TAG UINT32_C(0x3252474f) /* OGR2 */
#define PRESET_ORDER_SCENES_TAG UINT32_C(0x3352474f) /* OGR3: the whole gp100_preset_order_t */

_Static_assert(sizeof(gp100_preset_order_t) == 3u * GP100_USER_PRESETS, "OGR3 is the order and then the scenes");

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

/* Only songs of different presets that exist stay. */
static void drop_bad_scenes(gp100_preset_order_t *order)
{
    for (uint16_t i = 0u; i < GP100_USER_PRESETS; ++i) {
        uint8_t *scenes = order->scenes[i];
        unsigned kept = 0u;
        for (unsigned j = 0u; j < GP100_SONG_SCENES - 1u; ++j) {
            const uint8_t scene = scenes[j];
            scenes[j] = 0u;
            if (scene != 0u && scene <= GP100_USER_PRESETS && scene != i + 1u && (kept == 0u || scenes[0] != scene)) scenes[kept++] = scene;
        }
    }
}

static bool has_scene(const gp100_preset_order_t *order, uint16_t home, uint16_t slot)
{
    for (unsigned i = 0u; i < GP100_SONG_SCENES - 1u; ++i)
        if (order->scenes[home][i] == slot + 1u) return true;
    return false;
}

uint16_t gp100_preset_order_song(const gp100_preset_order_t *order, uint16_t position, uint16_t home, uint8_t positions[GP100_SONG_SCENES])
{
    const uint16_t slot = order->slots[position];
    uint16_t first = slot, count = 1u;
    if (home < GP100_USER_PRESETS && has_scene(order, order->slots[home], slot)) {
        first = order->slots[home];
    } else if (order->scenes[slot][0] == 0u) {
        uint16_t i = 0u;
        while (i < GP100_USER_PRESETS && !has_scene(order, order->slots[i], slot)) ++i;
        if (i < GP100_USER_PRESETS) first = order->slots[i];
    }
    positions[0] = (uint8_t)gp100_preset_order_position(order, first);
    while (count < GP100_SONG_SCENES && order->scenes[first][count - 1u] != 0u) {
        positions[count] = (uint8_t)gp100_preset_order_position(order, order->scenes[first][count - 1u] - 1u);
        ++count;
    }
    return count;
}

bool gp100_preset_order_song_valid(const uint8_t positions[GP100_SONG_SCENES])
{
    for (uint16_t i = 0u; i < GP100_SONG_SCENES; ++i) {
        if (positions[i] == GP100_NO_SCENE) return i != 0u;
        if (positions[i] >= GP100_USER_PRESETS) return false;
        for (uint16_t j = 0u; j < i; ++j)
            if (positions[i] == positions[j]) return false;
    }
    return true;
}

bool gp100_preset_order_set_song(gp100_preset_order_t *order, const uint8_t positions[GP100_SONG_SCENES])
{
    if (!gp100_preset_order_song_valid(positions)) return false;
    uint8_t *scenes = order->scenes[order->slots[positions[0]]];
    memset(scenes, 0, GP100_SONG_SCENES - 1u);
    for (uint16_t i = 1u; i < GP100_SONG_SCENES && positions[i] != GP100_NO_SCENE; ++i) scenes[i - 1u] = (uint8_t)(order->slots[positions[i]] + 1u);
    return true;
}

uint16_t gp100_preset_order_songs(const gp100_preset_order_t *order, uint16_t skip, uint8_t (*songs)[GP100_SONG_SCENES], uint16_t room)
{
    uint16_t found = 0u;
    for (uint16_t position = 0u; position < GP100_USER_PRESETS; ++position) {
        if (order->scenes[order->slots[position]][0] == 0u) continue;
        if (found >= skip && found - skip < room) {
            memset(songs[found - skip], GP100_NO_SCENE, GP100_SONG_SCENES);
            (void)gp100_preset_order_song(order, position, GP100_USER_PRESETS, songs[found - skip]);
        }
        ++found;
    }
    return found;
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
        drop_bad_scenes(order);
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
    bool scenes = false;
    for (size_t i = 0u; i < GP100_USER_PRESETS; ++i) scenes = scenes || order->scenes[i][0] != 0u;
    count = sizeof(*order);
    if (!scenes) {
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
