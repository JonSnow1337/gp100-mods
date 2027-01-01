#include "loop_storage.h"

#include "audio/transport/audio_transport.h"
#include "board/board.h"
#include "looper/loop_codec.h"
#include "protocol/midi/sysex/vendor_sysex_og_edit.h"
#include "storage/user_store.h"
#include "ui/screens/loops_screen.h"

#include "fsl_common.h"

#include <string.h>

#define GP100_LOOP_SETTLE_MS 1500u       /* a loop fades out within some blocks */
#define GP100_LOOP_RECEIVE_MS 5000u      /* the computer went away */
#define GP100_LOOP_RATE 44100u

typedef enum
{
    kGP100_LoopIdle,
    kGP100_LoopSettling,        /* SAVE: until the loop is at rest. LOAD: until the old one has faded out */
    kGP100_LoopWorking
} gp100_loop_phase_t;

GP100_SDRAM_BSS_SECTION_ALIGN(static gp100_user_store_t s_store, 32);
static gp100_firmware_runtime_t *s_runtime;
static gp100_loop_phase_t s_phase;
static uint8_t s_job;                   /* gp100_loop_job_t */
static uint8_t s_result;                /* gp100_loop_result_t */
static bool s_quiet;                    /* the outputs are silent for the flash */
static uint32_t s_sinceMs;
static gp100_user_entry_t s_entry;      /* LOAD */
static gp100_loop_codec_t s_codec;      /* SAVE and LOAD */
static uint32_t s_revision, s_frames, s_at;
static unsigned s_channels;
/* GET has its own codec: a player may load or save while nothing is fetched, and a fetch ends when the loop changes. */
static struct
{
    bool open;
    gp100_loop_codec_t codec;
    unsigned channels;
    uint32_t revision, frames, at;      /* next frame */
    uint32_t bytes, sent, crc;
    uint8_t block[2u * GP100_LOOP_BLOCK_BYTES];
    size_t left;                        /* of block */
    uint8_t piece[GP100_STORE_PIECE];   /* the last one */
    size_t pieceSize;
    uint32_t pieceAt;
} s_get;
static struct
{
    gp100_user_entry_t entry;
    uint16_t changes;
    bool valid;
} s_readEntry;

static uint32_t GP100_LoopNow(void)
{
    return g_gp100_board_state.milliseconds;
}

static uint32_t GP100_LoopGet32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

static void GP100_LoopPut32(uint8_t *bytes, uint32_t value)
{
    for (unsigned i = 0u; i < 4u; ++i)
    {
        bytes[i] = (uint8_t)(value >> (8u * i));
    }
}

static bool GP100_LoopQuiet(void)
{
    /* Each time: another write (a setting) may have let the sound back in. */
    s_quiet = GP100_AudioTransportBeginFlashWrite() || s_quiet;
    return s_quiet;
}

static void GP100_LoopSound(void)
{
    if (s_quiet)
    {
        GP100_AudioTransportEndFlashWrite();
        s_quiet = false;
    }
}

static void GP100_LoopEnd(gp100_loop_result_t result)
{
    gp100_loops_screen_t *const screen = &s_runtime->ui.loops;

    gp100_user_store_cancel(&s_store);
    if (s_runtime->looper.loading)
    {
        const uint32_t mask = DisableGlobalIRQ();
        gp100_looper_load_end(&s_runtime->looper, 0u, false);
        EnableGlobalIRQ(mask);
    }
    GP100_LoopSound();
    s_phase = kGP100_LoopIdle;
    s_job = GP100_LOOP_JOB_NONE;
    s_result = (uint8_t)result;
    screen->job = GP100_LOOP_JOB_NONE;
    screen->result = s_result;
    if (result == GP100_LOOP_RESULT_LOADED)
    {
        screen->open = false;       /* the Looper shows it, ready to play */
    }
}

static void GP100_LoopStart(gp100_loop_job_t job, gp100_loop_phase_t phase)
{
    s_job = (uint8_t)job;
    s_phase = phase;
    s_result = GP100_LOOP_RESULT_NONE;
    s_sinceMs = GP100_LoopNow();
    s_runtime->ui.loops.job = s_job;
    s_runtime->ui.loops.percent = 0u;
    s_runtime->ui.loops.result = GP100_LOOP_RESULT_NONE;
}

static bool GP100_LoopEvent(gp100_looper_button_t button)
{
    bool cleared;
    const uint32_t mask = DisableGlobalIRQ();
    const bool done = gp100_looper_screen_press(&s_runtime->looper, &s_runtime->settings, button, &cleared);

    EnableGlobalIRQ(mask);
    return done;
}

/* "Loop 1", "Loop 2": one more than the highest there is. */
static void GP100_LoopName(char name[GP100_USER_STORE_NAME_BYTES])
{
    gp100_user_entry_t entry;
    unsigned highest = 0u;
    char digits[8];
    size_t count = 0u;
    size_t at = 5u;

    for (size_t i = 0u; gp100_user_store_entry(&s_store, i, &entry); ++i)
    {
        unsigned number = 0u;
        const char *c = entry.name + 5;

        if (entry.type != GP100_USER_STORE_TYPE_LOOP || memcmp(entry.name, "Loop ", 5u) != 0)
        {
            continue;
        }
        while (*c >= '0' && *c <= '9' && number < 10000u)
        {
            number = number * 10u + (unsigned)(*c++ - '0');
        }
        if (*c == '\0' && number < 10000u && number > highest)
        {
            highest = number;
        }
    }
    memset(name, 0, GP100_USER_STORE_NAME_BYTES);
    memcpy(name, "Loop ", 5u);
    ++highest;
    do
    {
        digits[count++] = (char)('0' + highest % 10u);
        highest /= 10u;
    } while (highest != 0u);
    while (count != 0u)
    {
        name[at++] = digits[--count];
    }
}

static void GP100_LoopDescribe(uint8_t info[GP100_USER_STORE_INFO_BYTES], unsigned channels, uint32_t frames)
{
    const gp100_looper_engine_t *const looper = &s_runtime->looper;
    const uint16_t tempo = looper->synced_loop || s_runtime->ui.drum_enabled || gp100_looper_drums_in(&s_runtime->settings)
                               ? looper->drum_tempo : 0u;

    memset(info, 0, GP100_USER_STORE_INFO_BYTES);
    info[GP100_LOOP_INFO_CODEC] = GP100_LOOP_CODEC_LMS4;
    info[GP100_LOOP_INFO_CHANNELS] = (uint8_t)channels;
    info[GP100_LOOP_INFO_POSITION] = (uint8_t)looper->position;
    info[GP100_LOOP_INFO_FLAGS] = looper->synced_loop ? GP100_LOOP_FLAG_SEAMLESS : 0u;
    GP100_LoopPut32(&info[GP100_LOOP_INFO_RATE], GP100_LOOP_RATE);
    GP100_LoopPut32(&info[GP100_LOOP_INFO_FRAMES], frames);
    info[GP100_LOOP_INFO_TEMPO] = (uint8_t)tempo;
    info[GP100_LOOP_INFO_TEMPO + 1u] = (uint8_t)(tempo >> 8);
}

static unsigned GP100_LoopChannels(void)
{
    return s_runtime->looper.position == GP100_LOOPER_POST_EFFECTS ? 2u : 1u;
}

/* The next 40 frames of the loop as 16-bit samples, silence behind its end. */
static void GP100_LoopFetch(uint32_t frame, unsigned channels, int16_t samples[2u * GP100_LOOP_BLOCK_FRAMES])
{
    int32_t raw[2u * GP100_LOOP_BLOCK_FRAMES];
    const size_t count = (size_t)channels * GP100_LOOP_BLOCK_FRAMES;
    const uint32_t mask = DisableGlobalIRQ();

    gp100_looper_read(&s_runtime->looper, (size_t)frame * channels, raw, count);
    EnableGlobalIRQ(mask);
    for (size_t i = 0u; i < count; ++i)
    {
        const int32_t value = (raw[i] + 128) >> 8;
        samples[i] = (int16_t)(value > 32767 ? 32767 : value < -32768 ? -32768 : value);
    }
}

static void GP100_LoopStartSave(void)
{
    const gp100_looper_engine_t *const looper = &s_runtime->looper;

    if (looper->recorded_samples == 0u || looper->state == GP100_LOOPER_IDLE || looper->count_in_wait || looper->loading)
    {
        GP100_LoopEnd(GP100_LOOP_RESULT_NO_LOOP);
        return;
    }
    if (gp100_loops_screen_is_stored(&s_runtime->ui.loops, looper))
    {
        GP100_LoopEnd(GP100_LOOP_RESULT_ALREADY);
        return;
    }
    if (looper->state != GP100_LOOPER_STOPPED && !GP100_LoopEvent(GP100_LOOPER_BUTTON_STOP))
    {
        GP100_LoopEnd(GP100_LOOP_RESULT_FAILED);
        return;
    }
    GP100_LoopStart(GP100_LOOP_JOB_SAVE, kGP100_LoopSettling);
}

static void GP100_LoopBeginSave(void)
{
    uint8_t info[GP100_USER_STORE_INFO_BYTES];
    char name[GP100_USER_STORE_NAME_BYTES];

    s_channels = GP100_LoopChannels();
    s_frames = (uint32_t)(s_runtime->looper.recorded_samples / s_channels);
    s_revision = s_runtime->looper.revision;
    s_at = 0u;
    gp100_loop_codec_reset(&s_codec);
    GP100_LoopDescribe(info, s_channels, s_frames);
    GP100_LoopName(name);
    if (!gp100_user_store_fits(&s_store, gp100_loop_bytes(s_frames, s_channels)))
    {
        GP100_LoopEnd(GP100_LOOP_RESULT_FULL);
    }
    else if (!gp100_user_store_begin(&s_store, GP100_USER_STORE_TYPE_LOOP, name, info, gp100_loop_bytes(s_frames, s_channels)))
    {
        GP100_LoopEnd(GP100_LOOP_RESULT_FAILED);
    }
    else
    {
        s_phase = kGP100_LoopWorking;
    }
}

/* Once the loop was readable, nothing writes into it without a new revision; playing and stopping do no harm. */
static bool GP100_LoopUnchanged(uint32_t revision)
{
    return s_runtime->looper.revision == revision && !s_runtime->looper.loading;
}

/* Up to the next sector that is written. */
static void GP100_LoopSaveStep(void)
{
    int16_t samples[2u * GP100_LOOP_BLOCK_FRAMES];
    uint8_t block[2u * GP100_LOOP_BLOCK_BYTES];
    const uint32_t sector = s_store.written / GP100_FLASH_SECTOR_SIZE;

    if (!GP100_LoopUnchanged(s_revision))
    {
        GP100_LoopEnd(GP100_LOOP_RESULT_CHANGED);
        return;
    }
    if (!GP100_LoopQuiet())
    {
        GP100_LoopEnd(GP100_LOOP_RESULT_FAILED);
        return;
    }
    while (s_at < s_frames && s_store.written / GP100_FLASH_SECTOR_SIZE == sector)
    {
        GP100_LoopFetch(s_at, s_channels, samples);
        gp100_loop_encode_block(&s_codec, s_channels, samples, block);
        if (!gp100_user_store_write(&s_store, block, s_channels * GP100_LOOP_BLOCK_BYTES))
        {
            GP100_LoopEnd(GP100_LOOP_RESULT_FAILED);
            return;
        }
        s_at += GP100_LOOP_BLOCK_FRAMES;
    }
    if (s_at >= s_frames)
    {
        uint32_t id = 0u;
        const bool changed = !GP100_LoopUnchanged(s_revision);
        const bool stored = !changed && gp100_user_store_finish(&s_store, &id);
        if (stored)
        {
            s_runtime->ui.loops.stored_revision = s_revision;
            s_runtime->ui.loops.stored_id = id;
        }
        GP100_LoopEnd(changed ? GP100_LOOP_RESULT_CHANGED : stored ? GP100_LOOP_RESULT_SAVED : GP100_LOOP_RESULT_FAILED);
    }
}

static bool GP100_LoopCanLoad(const gp100_user_entry_t *entry)
{
    const uint8_t *const info = entry->info;
    const unsigned channels = info[GP100_LOOP_INFO_CHANNELS];
    const unsigned position = info[GP100_LOOP_INFO_POSITION];
    const uint32_t frames = GP100_LoopGet32(&info[GP100_LOOP_INFO_FRAMES]);
    const uint32_t sounding = position == GP100_LOOPER_POST_EFFECTS ? 2u : 1u;

    return entry->type == GP100_USER_STORE_TYPE_LOOP && info[GP100_LOOP_INFO_CODEC] == GP100_LOOP_CODEC_LMS4 &&
           position <= GP100_LOOPER_PRE_EFFECTS && channels >= 1u && channels <= sounding &&
           GP100_LoopGet32(&info[GP100_LOOP_INFO_RATE]) == GP100_LOOP_RATE && frames != 0u &&
           frames <= s_runtime->looper.storage_capacity_samples / sounding && entry->length == gp100_loop_bytes(frames, channels);
}

static bool GP100_LoopDataIsWhole(const gp100_user_entry_t *entry)
{
    uint8_t part[256];
    uint32_t crc = 0u;

    for (uint32_t at = 0u; at < entry->length; at += sizeof(part))
    {
        const size_t size = entry->length - at < sizeof(part) ? entry->length - at : sizeof(part);
        if (!gp100_user_store_read(&s_store, entry, at, part, size))
        {
            return false;
        }
        crc = gp100_user_store_crc(crc, part, size);
    }
    return crc == entry->crc;
}

static void GP100_LoopStartLoad(uint32_t id)
{
    if (!gp100_ui_runtime_has_looper() || !gp100_user_store_find(&s_store, id, &s_entry))
    {
        GP100_LoopEnd(GP100_LOOP_RESULT_FAILED);
        return;
    }
    /* Before the old loop goes. */
    if (!GP100_LoopCanLoad(&s_entry) || !GP100_LoopDataIsWhole(&s_entry))
    {
        GP100_LoopEnd(GP100_LOOP_RESULT_DAMAGED);
        return;
    }
    if (!GP100_LoopEvent(GP100_LOOPER_BUTTON_CLEAR))
    {
        GP100_LoopEnd(GP100_LOOP_RESULT_FAILED);
        return;
    }
    GP100_LoopStart(GP100_LOOP_JOB_LOAD, kGP100_LoopSettling);
    s_channels = s_entry.info[GP100_LOOP_INFO_CHANNELS];
    s_frames = GP100_LoopGet32(&s_entry.info[GP100_LOOP_INFO_FRAMES]);
    s_at = 0u;
    gp100_loop_codec_reset(&s_codec);
}

/* About what a sector holds. Returns true when the loop is in. */
static bool GP100_LoopLoadStep(void)
{
    const unsigned sounding = s_entry.info[GP100_LOOP_INFO_POSITION] == GP100_LOOPER_POST_EFFECTS ? 2u : 1u;
    int16_t samples[2u * GP100_LOOP_BLOCK_FRAMES];
    int32_t raw[2u * GP100_LOOP_BLOCK_FRAMES];
    uint8_t block[2u * GP100_LOOP_BLOCK_BYTES];
    const size_t size = s_channels * GP100_LOOP_BLOCK_BYTES;

    for (unsigned i = 0u; i < 100u && s_at < s_frames; ++i)
    {
        const uint32_t frames = s_frames - s_at < GP100_LOOP_BLOCK_FRAMES ? s_frames - s_at : GP100_LOOP_BLOCK_FRAMES;

        if (!gp100_user_store_read(&s_store, &s_entry, s_at / GP100_LOOP_BLOCK_FRAMES * (uint32_t)size, block, size))
        {
            GP100_LoopEnd(GP100_LOOP_RESULT_DAMAGED);
            return false;
        }
        gp100_loop_decode_block(&s_codec, s_channels, block, samples);
        for (uint32_t frame = 0u; frame < frames; ++frame)
        {
            for (unsigned side = 0u; side < sounding; ++side)
            {
                raw[frame * sounding + side] = (int32_t)samples[frame * s_channels + (s_channels == 2u ? side : 0u)] * 256;
            }
        }
        if (!gp100_looper_load_write(&s_runtime->looper, (size_t)s_at * sounding, raw, (size_t)frames * sounding))
        {
            GP100_LoopEnd(GP100_LOOP_RESULT_FAILED);
            return false;
        }
        s_at += frames;
    }
    if (s_at < s_frames)
    {
        return false;
    }
    const uint32_t mask = DisableGlobalIRQ();
    gp100_looper_load_end(&s_runtime->looper, (size_t)s_frames * sounding,
                          (s_entry.info[GP100_LOOP_INFO_FLAGS] & GP100_LOOP_FLAG_SEAMLESS) != 0u);
    EnableGlobalIRQ(mask);
    (void)gp100_settings_set_i16(&s_runtime->settings, GP100_SETTINGS_LOOPER_POSITION, (int16_t)s_runtime->looper.position);
    gp100_settings_update_crc(&s_runtime->settings);
    s_runtime->ui.loops.stored_revision = s_runtime->looper.revision;
    s_runtime->ui.loops.stored_id = s_entry.id;
    GP100_LoopEnd(GP100_LOOP_RESULT_LOADED);
    return true;
}

static bool GP100_LoopDelete(uint32_t id)
{
    const bool gone = GP100_LoopQuiet() && gp100_user_store_delete(&s_store, id);

    if (gone && id == s_runtime->ui.loops.stored_id)
    {
        s_runtime->ui.loops.stored_id = 0u;     /* the loop in the looper can be saved again */
    }
    GP100_LoopEnd(gone ? GP100_LOOP_RESULT_DELETED : GP100_LOOP_RESULT_FAILED);
    return gone;
}

bool GP100_LoopStorageBusy(void)
{
    return s_job != GP100_LOOP_JOB_NONE;
}

void GP100_LoopStorageInitialize(gp100_firmware_runtime_t *runtime, const gp100_flash_update_hooks_t *hooks)
{
    s_runtime = runtime;
    s_phase = kGP100_LoopIdle;
    s_job = GP100_LOOP_JOB_NONE;
    s_result = GP100_LOOP_RESULT_NONE;
    s_quiet = false;
    s_get.open = false;
    s_readEntry.valid = false;
    gp100_user_store_init(&s_store, (const uint8_t *)(uintptr_t)(UINT32_C(0x60000000) + GP100_USER_STORE_BASE), hooks);
    gp100_loops_screen_set_store(&s_store);
}

gp100_loop_storage_updates_t GP100_LoopStorageService(void)
{
    gp100_loop_storage_updates_t updates = {false, false};

    if (s_runtime == NULL)
    {
        return updates;
    }
    gp100_loops_screen_t *const screen = &s_runtime->ui.loops;
    const uint8_t request = screen->request;
    const uint8_t percent = screen->percent;

    screen->request = GP100_LOOP_JOB_NONE;
    if (request == GP100_LOOP_JOB_CANCEL)
    {
        if (GP100_LoopStorageBusy())
        {
            GP100_LoopEnd(GP100_LOOP_RESULT_CANCELLED);
        }
        updates.redraw = true;
        return updates;
    }
    if (request != GP100_LOOP_JOB_NONE && !GP100_LoopStorageBusy())
    {
        if (request == GP100_LOOP_JOB_SAVE) GP100_LoopStartSave();
        else if (request == GP100_LOOP_JOB_LOAD) GP100_LoopStartLoad(screen->request_id);
        else if (request == GP100_LOOP_JOB_DELETE) (void)GP100_LoopDelete(screen->request_id);
        updates.redraw = true;
        return updates;             /* the picture with the bar first */
    }
    if (s_phase == kGP100_LoopIdle)
    {
        return updates;
    }
    const uint32_t waited = GP100_LoopNow() - s_sinceMs;
    if (s_job == GP100_LOOP_JOB_RECEIVE)
    {
        if (waited >= GP100_LOOP_RECEIVE_MS)
        {
            GP100_LoopEnd(GP100_LOOP_RESULT_CANCELLED);
        }
    }
    else if (s_phase == kGP100_LoopSettling)
    {
        if (s_job == GP100_LOOP_JOB_SAVE && s_runtime->looper.state == GP100_LOOPER_STOPPED && gp100_looper_readable(&s_runtime->looper))
        {
            GP100_LoopBeginSave();
        }
        else if (s_job == GP100_LOOP_JOB_LOAD)
        {
            const uint32_t mask = DisableGlobalIRQ();
            if (gp100_looper_load_begin(&s_runtime->looper, (gp100_looper_position_t)s_entry.info[GP100_LOOP_INFO_POSITION]))
            {
                s_phase = kGP100_LoopWorking;
            }
            EnableGlobalIRQ(mask);
        }
        if (s_phase == kGP100_LoopSettling && waited >= GP100_LOOP_SETTLE_MS)
        {
            GP100_LoopEnd(GP100_LOOP_RESULT_FAILED);
        }
    }
    else if (s_job == GP100_LOOP_JOB_SAVE)
    {
        GP100_LoopSaveStep();
    }
    else if (s_job == GP100_LOOP_JOB_LOAD)
    {
        updates.settings = GP100_LoopLoadStep();
    }
    if (s_job == GP100_LOOP_JOB_SAVE || s_job == GP100_LOOP_JOB_LOAD)
    {
        screen->percent = (uint8_t)(s_frames != 0u && s_phase == kGP100_LoopWorking ? (uint64_t)s_at * 100u / s_frames : 0u);
    }
    else if (s_job == GP100_LOOP_JOB_RECEIVE)
    {
        screen->percent = (uint8_t)((uint64_t)s_store.written * 100u / s_store.next.length);
    }
    updates.redraw = s_job == GP100_LOOP_JOB_NONE || screen->percent != percent;
    return updates;
}

/* ---- the computer */

bool GP100_LoopStorageAddress(uint32_t address)
{
    return (address & UINT32_C(0xffffff00)) == GP100_STORE_COMMANDS;
}

static size_t GP100_LoopPack(const uint8_t *data, size_t size, uint8_t *packed)
{
    size_t length = 0u;

    for (size_t at = 0u; at < size; at += 7u)
    {
        uint8_t *const top = &packed[length++];
        *top = 0u;
        for (size_t i = 0u; i < 7u && at + i < size; ++i)
        {
            *top |= (uint8_t)(data[at + i] >> 7 << i);
            packed[length++] = data[at + i] & 0x7fu;
        }
    }
    return length;
}

static size_t GP100_LoopUnpack(const uint8_t *packed, size_t length, uint8_t data[GP100_STORE_PIECE])
{
    size_t size = 0u;

    if (length > GP100_STORE_PIECE / 7u * 8u || length % 8u == 1u)
    {
        return 0u;
    }
    for (size_t at = 0u; at < length; at += 8u)
    {
        for (size_t i = 1u; i < 8u && at + i < length; ++i)
        {
            data[size++] = (uint8_t)((packed[at + i] & 0x7fu) | (packed[at] >> (i - 1u) & 1u) << 7);
        }
    }
    return size;
}

_Static_assert(GP100_SYSEX_MIN_MESSAGE_BYTES + 2u * 5u + GP100_STORE_PIECE / 7u * 8u <= GP100_SYSEX_FACTORY_MAX_MESSAGE_BYTES,
               "A piece must fit in a message");

static void GP100_LoopReply(uint32_t address, const uint8_t *raw, size_t rawSize, const uint8_t *data, size_t dataSize,
                            uint8_t *response, size_t *responseSize)
{
    uint8_t payload[GP100_SYSEX_FACTORY_MAX_MESSAGE_BYTES];
    size_t length;

    if (!gp100_sysex_nibble_encode(raw, rawSize, payload, sizeof(payload), &length))
    {
        return;
    }
    length += GP100_LoopPack(data, dataSize, payload + length);
    (void)gp100_sysex_build_response(address, payload, length, response, GP100_SYSEX_FACTORY_MAX_MESSAGE_BYTES, responseSize);
}

static bool GP100_LoopGetBegin(uint8_t info[GP100_USER_STORE_INFO_BYTES])
{
    s_get.open = false;
    if (!gp100_looper_readable(&s_runtime->looper))
    {
        return false;
    }
    memset(&s_get, 0, sizeof(s_get));
    s_get.channels = GP100_LoopChannels();
    s_get.frames = (uint32_t)(s_runtime->looper.recorded_samples / s_get.channels);
    s_get.revision = s_runtime->looper.revision;
    s_get.bytes = gp100_loop_bytes(s_get.frames, s_get.channels);
    gp100_loop_codec_reset(&s_get.codec);
    GP100_LoopDescribe(info, s_get.channels, s_get.frames);
    s_get.open = true;
    return true;
}

static bool GP100_LoopGetPiece(uint32_t offset)
{
    const size_t blockSize = s_get.channels * GP100_LOOP_BLOCK_BYTES;
    int16_t samples[2u * GP100_LOOP_BLOCK_FRAMES];

    if (!s_get.open || !GP100_LoopUnchanged(s_get.revision))
    {
        s_get.open = false;
        return false;
    }
    if (s_get.pieceSize != 0u && offset == s_get.pieceAt)
    {
        return true;
    }
    if (offset != s_get.sent || offset >= s_get.bytes)
    {
        return false;
    }
    s_get.pieceAt = offset;
    s_get.pieceSize = 0u;
    while (s_get.pieceSize < GP100_STORE_PIECE && s_get.sent < s_get.bytes)
    {
        if (s_get.left == 0u)
        {
            GP100_LoopFetch(s_get.at, s_get.channels, samples);
            gp100_loop_encode_block(&s_get.codec, s_get.channels, samples, s_get.block);
            s_get.at += GP100_LOOP_BLOCK_FRAMES;
            s_get.left = blockSize;
        }
        const size_t room = GP100_STORE_PIECE - s_get.pieceSize;
        const size_t part = s_get.left < room ? s_get.left : room;
        memcpy(&s_get.piece[s_get.pieceSize], &s_get.block[blockSize - s_get.left], part);
        s_get.pieceSize += part;
        s_get.left -= part;
        s_get.sent += (uint32_t)part;
    }
    s_get.crc = gp100_user_store_crc(s_get.crc, s_get.piece, s_get.pieceSize);
    return true;
}

static uint8_t GP100_LoopReceive(uint32_t offset, const uint8_t *data, size_t size)
{
    if (s_job != GP100_LOOP_JOB_RECEIVE)
    {
        return GP100_OG_EDIT_REJECTED;
    }
    s_sinceMs = GP100_LoopNow();
    if (size != 0u && offset + size == s_store.written)
    {
        return GP100_OG_EDIT_OK;            /* the answer to it was lost */
    }
    if (size == 0u || offset != s_store.written)
    {
        return GP100_OG_EDIT_BAD_PARAMETER;
    }
    const bool writes = offset % GP100_FLASH_SECTOR_SIZE + size >= GP100_FLASH_SECTOR_SIZE;
    if ((writes && !GP100_LoopQuiet()) || !gp100_user_store_write(&s_store, data, size))
    {
        GP100_LoopEnd(GP100_LOOP_RESULT_FAILED);
        return GP100_OG_EDIT_REJECTED;
    }
    s_sinceMs = GP100_LoopNow();
    return GP100_OG_EDIT_OK;
}

void GP100_LoopStorageHandle(const gp100_sysex_view_t *request, uint8_t *response, size_t *responseSize)
{
    const uint32_t address = request->address;
    const bool withData = address == GP100_STORE_DATA;
    const bool reads = address <= GP100_STORE_READ || (address >= GP100_LOOP_GET && address <= GP100_LOOP_GET_END);
    uint8_t raw[64];
    uint8_t piece[GP100_STORE_PIECE];
    uint8_t out[1u + 1u + 1u + 14u + GP100_USER_STORE_NAME_BYTES + GP100_USER_STORE_INFO_BYTES] = {GP100_OG_EDIT_BAD_REQUEST};
    size_t outSize = 1u;
    size_t rawSize = 0u;
    size_t pieceSize = 0u;
    const uint8_t *data = NULL;
    size_t dataSize = 0u;
    gp100_user_entry_t entry;

    if (s_runtime == NULL || *responseSize != 0u || request->device_id != GP100_SYSEX_FACTORY_DEVICE_ID)
    {
        return;
    }
    if (request->message_class != (reads ? GP100_SYSEX_REQUEST_CLASS : GP100_SYSEX_RESPONSE_CLASS) ||
        (withData && request->payload_length < 8u) ||
        (request->payload_length != 0u &&
         !gp100_sysex_nibble_decode(request->payload, withData ? 8u : request->payload_length, raw, sizeof(raw), &rawSize)))
    {
        GP100_LoopReply(address, out, 1u, NULL, 0u, response, responseSize);
        return;
    }
    if (withData)
    {
        pieceSize = GP100_LoopUnpack(request->payload + 8u, request->payload_length - 8u, piece);
    }
    switch (address)
    {
        case GP100_STORE_INFO:
            if (rawSize != 0u)
                break;
            out[0] = GP100_OG_EDIT_OK;
            out[1] = GP100_USER_STORE_LAYOUT;
            out[2] = (uint8_t)GP100_USER_STORE_SECTORS;
            out[3] = (uint8_t)(GP100_USER_STORE_SECTORS >> 8);
            out[4] = (uint8_t)s_store.free_sectors;
            out[5] = (uint8_t)(s_store.free_sectors >> 8);
            out[6] = s_store.count;
            out[7] = GP100_USER_STORE_ENTRIES;
            out[8] = s_job;
            out[9] = s_runtime->ui.loops.percent;
            out[10] = s_result;
            out[11] = (uint8_t)s_store.changes;
            out[12] = (uint8_t)(s_store.changes >> 8);
            outSize = 13u;
            break;
        case GP100_STORE_ENTRY:
            if (rawSize != 1u)
                break;
            if (!gp100_user_store_entry(&s_store, raw[0], &entry))
            {
                out[0] = GP100_OG_EDIT_BAD_PARAMETER;
                break;
            }
            out[0] = GP100_OG_EDIT_OK;
            out[1] = raw[0];
            out[2] = entry.type;
            GP100_LoopPut32(&out[3], entry.id);
            GP100_LoopPut32(&out[7], entry.length);
            GP100_LoopPut32(&out[11], entry.crc);
            out[15] = (uint8_t)entry.sectors;
            out[16] = (uint8_t)(entry.sectors >> 8);
            memcpy(&out[17], entry.name, sizeof(entry.name));
            memcpy(&out[17u + sizeof(entry.name)], entry.info, sizeof(entry.info));
            outSize = 17u + sizeof(entry.name) + sizeof(entry.info);
            break;
        case GP100_STORE_READ:
        {
            if (rawSize != 8u)
                break;
            const uint32_t id = GP100_LoopGet32(raw);
            const uint32_t offset = GP100_LoopGet32(&raw[4]);

            if (!s_readEntry.valid || s_readEntry.entry.id != id || s_readEntry.changes != s_store.changes)
            {
                s_readEntry.valid = gp100_user_store_find(&s_store, id, &s_readEntry.entry);
                s_readEntry.changes = s_store.changes;
            }
            out[0] = GP100_OG_EDIT_BAD_PARAMETER;
            if (s_readEntry.valid && offset < s_readEntry.entry.length)
            {
                const uint32_t left = s_readEntry.entry.length - offset;
                pieceSize = left < GP100_STORE_PIECE ? left : GP100_STORE_PIECE;
                if (gp100_user_store_read(&s_store, &s_readEntry.entry, offset, piece, pieceSize))
                {
                    out[0] = GP100_OG_EDIT_OK;
                    memcpy(&out[1], &raw[4], 4u);
                    outSize = 5u;
                    data = piece;
                    dataSize = pieceSize;
                }
            }
            break;
        }
        case GP100_STORE_BEGIN:
        {
            if (rawSize != 5u + GP100_USER_STORE_NAME_BYTES + GP100_USER_STORE_INFO_BYTES || raw[0] == 0u)
                break;
            const uint32_t length = GP100_LoopGet32(&raw[1]);
            char name[GP100_USER_STORE_NAME_BYTES + 1u] = {0};

            memcpy(name, &raw[5], GP100_USER_STORE_NAME_BYTES);
            out[0] = GP100_OG_EDIT_REJECTED;
            if (GP100_LoopStorageBusy())
                break;
            if (!gp100_user_store_fits(&s_store, length))
            {
                out[0] = GP100_OG_EDIT_FULL;
            }
            else if (gp100_user_store_begin(&s_store, raw[0], name, &raw[5u + GP100_USER_STORE_NAME_BYTES], length))
            {
                GP100_LoopStart(GP100_LOOP_JOB_RECEIVE, kGP100_LoopWorking);
                out[0] = GP100_OG_EDIT_OK;
            }
            break;
        }
        case GP100_STORE_DATA:
            out[0] = GP100_LoopReceive(GP100_LoopGet32(raw), piece, pieceSize);
            break;
        case GP100_STORE_COMMIT:
        {
            if (rawSize != 4u)
                break;
            uint32_t id = 0u;

            out[0] = GP100_OG_EDIT_REJECTED;
            if (s_job != GP100_LOOP_JOB_RECEIVE)
                break;
            if (s_store.written != s_store.next.length || s_store.crc != GP100_LoopGet32(raw))
            {
                GP100_LoopEnd(GP100_LOOP_RESULT_FAILED);
                out[0] = GP100_OG_EDIT_BAD_PARAMETER;
                break;
            }
            const bool stored = GP100_LoopQuiet() && gp100_user_store_finish(&s_store, &id);
            GP100_LoopEnd(stored ? GP100_LOOP_RESULT_SAVED : GP100_LOOP_RESULT_FAILED);
            if (stored)
            {
                out[0] = GP100_OG_EDIT_OK;
                GP100_LoopPut32(&out[1], id);
                outSize = 5u;
            }
            break;
        }
        case GP100_STORE_DELETE:
            if (rawSize != 4u)
                break;
            out[0] = GP100_OG_EDIT_REJECTED;
            if (GP100_LoopStorageBusy())
                break;
            out[0] = !gp100_user_store_find(&s_store, GP100_LoopGet32(raw), &entry) ? GP100_OG_EDIT_BAD_PARAMETER
                     : GP100_LoopDelete(entry.id) ? GP100_OG_EDIT_OK : GP100_OG_EDIT_REJECTED;
            break;
        case GP100_STORE_CANCEL:
            if (rawSize != 0u)
                break;
            if (GP100_LoopStorageBusy())
            {
                GP100_LoopEnd(GP100_LOOP_RESULT_CANCELLED);
            }
            out[0] = GP100_OG_EDIT_OK;
            break;
        case GP100_LOOP_GET:
            if (rawSize != 0u)
                break;
            out[0] = GP100_OG_EDIT_REJECTED;
            if (!GP100_LoopStorageBusy() && GP100_LoopGetBegin(&out[5]))
            {
                out[0] = GP100_OG_EDIT_OK;
                GP100_LoopPut32(&out[1], s_get.bytes);
                outSize = 5u + GP100_USER_STORE_INFO_BYTES;
            }
            break;
        case GP100_LOOP_GET_DATA:
            if (rawSize != 4u)
                break;
            out[0] = GP100_OG_EDIT_REJECTED;
            if (GP100_LoopGetPiece(GP100_LoopGet32(raw)))
            {
                out[0] = GP100_OG_EDIT_OK;
                memcpy(&out[1], raw, 4u);
                outSize = 5u;
                data = s_get.piece;
                dataSize = s_get.pieceSize;
            }
            break;
        case GP100_LOOP_GET_END:
            if (rawSize != 0u)
                break;
            out[0] = GP100_OG_EDIT_REJECTED;
            if (s_get.open && s_get.sent == s_get.bytes && GP100_LoopUnchanged(s_get.revision))
            {
                out[0] = GP100_OG_EDIT_OK;
                GP100_LoopPut32(&out[1], s_get.crc);
                outSize = 5u;
                s_runtime->ui.loops.fetched_revision = s_get.revision;
            }
            s_get.open = false;
            break;
        case GP100_LOOP_SAVE:
            if (rawSize != 0u)
                break;
            out[0] = GP100_OG_EDIT_REJECTED;
            if (!GP100_LoopStorageBusy())
            {
                GP100_LoopStartSave();
                out[0] = GP100_LoopStorageBusy() ? GP100_OG_EDIT_OK : GP100_OG_EDIT_REJECTED;
            }
            break;
        case GP100_LOOP_LOAD:
            if (rawSize != 4u)
                break;
            out[0] = GP100_OG_EDIT_REJECTED;
            if (!GP100_LoopStorageBusy())
            {
                GP100_LoopStartLoad(GP100_LoopGet32(raw));
                out[0] = GP100_LoopStorageBusy() ? GP100_OG_EDIT_OK : GP100_OG_EDIT_REJECTED;
            }
            break;
        default:
            break;
    }
    GP100_LoopReply(address, out, outSize, data, dataSize, response, responseSize);
}
