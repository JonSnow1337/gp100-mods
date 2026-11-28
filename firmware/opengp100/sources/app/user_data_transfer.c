#include "user_data_transfer.h"

#include "board/board.h"
#include "board/flash_storage.h"
#include "storage/preset_record.h"
#include "storage/user_data_schema.h"

#include <string.h>

#define GP100_USER_BACKUP_BEGIN UINT32_C(0x12002100)
#define GP100_USER_BACKUP_CHUNK UINT32_C(0x12002101)
#define GP100_USER_RESTORE_BEGIN UINT32_C(0x12002102)
#define GP100_USER_RESTORE_CHUNK UINT32_C(0x12002103)
#define GP100_USER_RESTORE_APPLY UINT32_C(0x12002104)
#define GP100_USER_TRANSFER_CLOSE UINT32_C(0x12002105)
#define GP100_USER_CHUNK_BYTES 128u
#define GP100_USER_BITMAP_BYTES ((GP100_FULL_USER_RESET_SECTOR_STEPS + 6u) / 7u)
#define GP100_USER_STAGING_TIMEOUT_MS 25000u
#define GP100_USER_REBOOT_TIMEOUT_MS 1000u

enum { kInvalid, kOk, kBusy, kChanged, kFlashError };
typedef enum
{
    kIdle,
    kReading,
    kStaging,
    kApplying,
    kRebooting
} transfer_phase_t;

GP100_SDRAM_NOINIT_SECTION_ALIGN(
    static uint8_t s_image[GP100_FULL_USER_RESET_SECTOR_STEPS * GP100_FLASH_SECTOR_SIZE], 32);
static transfer_phase_t s_phase;
static uint32_t s_restoreCrc;
static uint32_t s_activityMs;

_Static_assert(GP100_FLASH_SECTOR_SIZE % GP100_USER_CHUNK_BYTES == 0u,
    "User-data chunks must align within sectors");
_Static_assert(sizeof(s_image) / GP100_USER_CHUNK_BYTES <= UINT16_MAX,
    "A chunk index must fit in the protocol's 16-bit field");
_Static_assert(GP100_SYSEX_MIN_MESSAGE_BYTES + 5u + 2u * GP100_USER_CHUNK_BYTES <=
    GP100_SYSEX_FACTORY_MAX_MESSAGE_BYTES, "A chunk reply must fit in the USB MIDI buffer");

bool GP100_UserDataTransferAddress(uint32_t address)
{
    return address >= GP100_USER_BACKUP_BEGIN && address <= GP100_USER_TRANSFER_CLOSE;
}

static uint8_t *GP100_UserDataChunk(const uint8_t *encodedIndex)
{
    uint16_t index;

    if (!gp100_sysex_decode_u16(encodedIndex, &index) ||
        index >= sizeof(s_image) / GP100_USER_CHUNK_BYTES)
    {
        return NULL;
    }
    return s_image + (size_t)index * GP100_USER_CHUNK_BYTES;
}

static bool GP100_UserDataSnapshot(uint8_t *bitmap)
{
    for (size_t i = 0u; i < GP100_FULL_USER_RESET_SECTOR_STEPS; ++i)
    {
        const uint8_t *source = GP100_FlashStorageUserSector(i);
        uint8_t *destination = s_image + i * GP100_FLASH_SECTOR_SIZE;

        if (source == NULL)
        {
            return false;
        }
        memcpy(destination, source, GP100_FLASH_SECTOR_SIZE);
        if (bitmap != NULL && !gp100_flash_bytes_are_erased(destination, GP100_FLASH_SECTOR_SIZE))
        {
            bitmap[i / 7u] |= (uint8_t)(1u << (i % 7u));
        }
    }
    return true;
}

static bool GP100_UserDataReply(uint32_t address, const uint8_t *payload, size_t size,
    uint8_t *response, size_t *responseSize)
{
    return gp100_sysex_build_response(address, payload, size, response,
        GP100_SYSEX_FACTORY_MAX_MESSAGE_BYTES, responseSize);
}

bool GP100_UserDataTransferHandle(const gp100_sysex_view_t *request, bool ready,
    uint8_t *response, size_t *responseSize)
{
    uint8_t reply[5u + 2u * GP100_USER_CHUNK_BYTES] = {kInvalid};
    size_t length = 1u;
    uint8_t *chunk;
    size_t encodedLength;
    uint32_t currentCrc;
    uint32_t restoreCrc;

    if (request->device_id != GP100_SYSEX_FACTORY_DEVICE_ID ||
        request->message_class != GP100_SYSEX_RESPONSE_CLASS ||
        *responseSize != 0u || s_phase >= kApplying)
    {
        return false;
    }

    switch (request->address)
    {
        case GP100_USER_BACKUP_BEGIN:
            if (request->payload_length != 0u)
                break;
            if (!ready || s_phase == kStaging)
            {
                reply[0] = kBusy;
                break;
            }
            if (GP100_UserDataSnapshot(&reply[14]))
            {
                s_phase = kReading;
                reply[0] = kOk;
                reply[1] = GP100_USER_DATA_SCHEMA;
                gp100_sysex_encode_u16(GP100_FULL_USER_RESET_SECTOR_STEPS, &reply[2]);
                gp100_sysex_encode_u32(gp100_crc32(s_image, sizeof(s_image)), &reply[6]);
                length = 14u + GP100_USER_BITMAP_BYTES;
            }
            break;
        case GP100_USER_BACKUP_CHUNK:
            if (s_phase == kReading && request->payload_length == 4u &&
                (chunk = GP100_UserDataChunk(request->payload)) != NULL &&
                gp100_sysex_nibble_encode(chunk, GP100_USER_CHUNK_BYTES, &reply[5],
                    sizeof(reply) - 5u, &encodedLength))
            {
                reply[0] = kOk;
                memcpy(&reply[1], request->payload, 4u);
                length = 5u + encodedLength;
            }
            break;
        case GP100_USER_RESTORE_BEGIN:
            if (request->payload_length != 20u ||
                memcmp(request->payload, "REST", 4u) != 0 ||
                !gp100_sysex_decode_u32(&request->payload[4], &currentCrc) ||
                !gp100_sysex_decode_u32(&request->payload[12], &restoreCrc))
                break;
            if (!ready || s_phase == kStaging)
            {
                reply[0] = kBusy;
                break;
            }
            s_phase = kIdle;
            if (!GP100_UserDataSnapshot(NULL) || gp100_crc32(s_image, sizeof(s_image)) != currentCrc)
            {
                reply[0] = kChanged;
                break;
            }
            memset(s_image, 0xff, sizeof(s_image));
            s_restoreCrc = restoreCrc;
            s_phase = kStaging;
            s_activityMs = g_gp100_board_state.milliseconds;
            reply[0] = kOk;
            break;
        case GP100_USER_RESTORE_CHUNK:
            if (s_phase == kStaging && request->payload_length == 4u + 2u * GP100_USER_CHUNK_BYTES &&
                (chunk = GP100_UserDataChunk(request->payload)) != NULL &&
                gp100_sysex_nibble_decode(&request->payload[4], 2u * GP100_USER_CHUNK_BYTES,
                    chunk, GP100_USER_CHUNK_BYTES, &encodedLength))
            {
                s_activityMs = g_gp100_board_state.milliseconds;
                reply[0] = kOk;
                memcpy(&reply[1], request->payload, 4u);
                length = 5u;
            }
            break;
        case GP100_USER_RESTORE_APPLY:
            if (s_phase == kStaging && request->payload_length == 0u &&
                gp100_crc32(s_image, sizeof(s_image)) == s_restoreCrc)
            {
                s_phase = kApplying;
                return true;
            }
            break;
        case GP100_USER_TRANSFER_CLOSE:
            if (request->payload_length == 0u)
            {
                s_phase = kIdle;
                reply[0] = kOk;
            }
            break;
        default:
            return false;
    }
    return GP100_UserDataReply(request->address, reply, length, response, responseSize);
}

bool GP100_UserDataTransferActive(void)
{
    if (s_phase == kStaging &&
        (uint32_t)(g_gp100_board_state.milliseconds - s_activityMs) >= GP100_USER_STAGING_TIMEOUT_MS)
    {
        s_phase = kIdle;
    }
    return s_phase >= kStaging;
}

bool GP100_UserDataTransferApplying(void)
{
    return s_phase == kApplying;
}

void GP100_UserDataTransferApply(uint8_t *response, size_t *responseSize)
{
    uint8_t reply = kOk;

    for (size_t i = 0u; i < GP100_FULL_USER_RESET_SECTOR_STEPS; ++i)
    {
        if (!GP100_FlashStorageRestoreUserSector(i, s_image + i * GP100_FLASH_SECTOR_SIZE))
        {
            reply = kFlashError;
            break;
        }
    }
    (void)GP100_UserDataReply(GP100_USER_RESTORE_APPLY, &reply, 1u, response, responseSize);
    s_activityMs = g_gp100_board_state.milliseconds;
    s_phase = kRebooting;
}

bool GP100_UserDataTransferTakeReboot(bool usbResponseDrained)
{
    return s_phase == kRebooting &&
        (usbResponseDrained ||
         (uint32_t)(g_gp100_board_state.milliseconds - s_activityMs) >= GP100_USER_REBOOT_TIMEOUT_MS);
}
