/* Proof: the firmware's flash code never erases or writes the bootloader, recovery or the firmware itself.
 *
 * The real board/flash_storage.c is included below, unchanged. Only the chip is replaced: the ROM functions that erase and
 * program become checks. Every proof_* function starts from ANY state that the earlier calls could have left (state_ok) and
 * shows that state_ok still holds afterwards. So together they cover any number of calls in any order. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "board.h"
#include "fsl_common.h"
#include "fsl_romapi.h"

/* The flash map, written out here on purpose and not taken from the firmware's headers (docs/boot-chain.md). */
#define SPEC_RECOVERY_END  0x00080000u /* boot header, bootloader, recovery program */
#define SPEC_STORE_START   0x00320000u /* saved loops. Below: also OpenGP100 itself, and all that an update file writes (to 0x31faec) */
#define SPEC_STORE_END     0x00680000u /* from here to SPEC_USER_START: the cabinet bank */
#define SPEC_USER_START    0x006a9000u
#define SPEC_DEVICE_RECORD 0x007ff000u /* the pedal's identity, last sector */
#define SPEC_FLASH_END     0x00800000u

bool nondet_bool(void);
int nondet_int(void);
uint32_t nondet_u32(void);
size_t nondet_size(void);

/* Reads of the flash and copies give any bytes at all. That is more than the real ones can give, so nothing is missed. */
static void *any_copy(void *to, size_t size)
{
    __CPROVER_havoc_slice(to, size);
    return to;
}
bool gp100_flash_bytes_are_erased(const uint8_t *data, size_t size)
{
    (void)data; (void)size;
    return nondet_bool();
}
#define memcpy(to, from, size) any_copy((to), (size))
#define memcmp(a, b, size) nondet_int()
#define SCB_InvalidateDCache_by_Addr(address, size) ((void)(address), (void)(size))

#include FLASH_STORAGE_C
#undef memcpy
#undef memcmp

static bool g_deviceRecordMayGo;
static bool g_open;     /* the chip's registers, closed by the MPU outside an operation (board.c) */
static bool g_loopsMayGo;

static bool in_store(uint32_t address, size_t size)
{
    return address >= SPEC_STORE_START && (uint64_t)address + size <= SPEC_STORE_END;
}

void BOARD_SetFlashControllerOpen(bool open) { g_open = open; }
#define NEED_OPEN() __CPROVER_assert(g_open, "OPEN: the chip is only used while its registers are open")

static void check_target(uint32_t instance, const flexspi_nor_config_t *config, uint32_t address, uint32_t size)
{
#ifdef REACH
    __CPROVER_assert(false, "REACH: the chip is reached");
#endif
    NEED_OPEN();
    __CPROVER_assert(address >= SPEC_RECOVERY_END, "RECOVERY: bootloader and recovery are never touched");
    __CPROVER_assert(address >= SPEC_USER_START || in_store(address, size),
                     "FIRMWARE: outside the user data only the storage for loops is ever touched");
    __CPROVER_assert(!in_store(address, size) || g_loopsMayGo, "LOOPS: a reset, a restored backup and recovery leave saved loops alone");
    __CPROVER_assert((uint64_t)address + size <= SPEC_FLASH_END, "END: never past the end of the flash (it would wrap to 0)");
    __CPROVER_assert(address % size == 0u, "ALIGNED: a whole sector or page, not one that spills over");
    __CPROVER_assert((uint64_t)address + size <= SPEC_DEVICE_RECORD || g_deviceRecordMayGo,
                     "IDENTITY: the device record goes only on the way to recovery");
    __CPROVER_assert(instance == 0u && config == &s_flashConfig && config->sectorSize == 0x1000u && config->pageSize == 0x100u,
                     "CONFIG: the chip is told the right sector and page size");
}

status_t ROM_FLEXSPI_NorFlash_EraseSector(uint32_t instance, flexspi_nor_config_t *config, uint32_t address)
{
    check_target(instance, config, address, 0x1000u);
    return nondet_int();
}
status_t ROM_FLEXSPI_NorFlash_ProgramPage(uint32_t instance, flexspi_nor_config_t *config, uint32_t address, const uint32_t *data)
{
    __CPROVER_assert(__CPROVER_r_ok(data, 0x100u), "SOURCE: 256 readable bytes to program");
    check_target(instance, config, address, 0x100u);
    return nondet_int();
}
status_t ROM_FLEXSPI_NorFlash_Init(uint32_t instance, flexspi_nor_config_t *config)
{
    (void)instance; (void)config;
    NEED_OPEN();
    return nondet_int();
}
void ROM_FLEXSPI_NorFlash_ClearCache(uint32_t instance) { (void)instance; NEED_OPEN(); }
const uint32_t g_gp100_flexspi_config[128];

static bool state_ok(void)
{
    return !s_status.initialized || (s_flashConfig.sectorSize == 0x1000u && s_flashConfig.pageSize == 0x100u);
}
static void any_state(void)
{
    __CPROVER_havoc_object(&s_status);
    __CPROVER_havoc_object(&s_flashConfig);
    __CPROVER_havoc_object(s_programPage);
    s_status.initialized = nondet_bool();
    s_status.factory_reset_active = nondet_bool();
    s_fullUserReset = nondet_bool();
    g_deviceRecordMayGo = false;
    g_loopsMayGo = false;
    g_open = false;
    __CPROVER_assume(state_ok());
}
#define STATE_KEPT() do { __CPROVER_assert(state_ok(), "STATE: the next call starts from a good state"); \
    __CPROVER_assert(!g_open, "CLOSED: the chip's registers are closed again"); } while (0)

void proof_start(void)
{
    gp100_flash_update_hooks_t hooks;
    any_state();
    (void)GP100_FlashStorageInitialize(nondet_bool() ? &hooks : NULL);
    STATE_KEPT();
}
/* The hooks are handed out only by a successful start. */
void proof_hook_erase(void)
{
    any_state();
    __CPROVER_assume(s_status.initialized);
    g_loopsMayGo = true;
    (void)GP100_FlashStorageEraseSector(NULL, nondet_u32());
    STATE_KEPT();
}
void proof_hook_program(void)
{
    uint8_t page[0x100];
    any_state();
    __CPROVER_assume(s_status.initialized);
    g_loopsMayGo = true;
    (void)GP100_FlashStorageProgramPage(NULL, nondet_u32(), nondet_bool() ? page : NULL, nondet_size());
    STATE_KEPT();
}
void proof_restore_backup(void)
{
    static uint8_t sector[0x1000];
    any_state();
    (void)GP100_FlashStorageRestoreUserSector(nondet_size(), nondet_bool() ? sector : NULL);
    STATE_KEPT();
}
void proof_factory_reset_begin(void)
{
    any_state();
    (void)GP100_FlashStorageFactoryResetBegin(nondet_bool());
    STATE_KEPT();
}
/* A reset can only be active after a successful start (FactoryResetBegin). */
void proof_factory_reset_step(void)
{
    size_t steps;
    any_state();
    __CPROVER_assume(!s_status.factory_reset_active || s_status.initialized);
    (void)GP100_FlashStorageFactoryResetService(nondet_bool() ? &steps : NULL);
    STATE_KEPT();
}
void proof_enter_recovery(void)
{
    any_state();
    g_deviceRecordMayGo = true;
    (void)GP100_FlashStorageEraseDeviceRecord();
    STATE_KEPT();
}
/* The last guard before the chip, on its own: even a caller with a wrong address cannot reach the lower part. */
void proof_last_guard(void)
{
    any_state();
    __CPROVER_assume(s_status.initialized);
    g_deviceRecordMayGo = true;
    g_loopsMayGo = true;
    (void)GP100_FlashStorageErasePhysical(nondet_u32());
    STATE_KEPT();
}
/* The list of allowed areas, on its own, for every address and every size. */
void proof_allowed_list(void)
{
    const uint32_t address = nondet_u32();
    const size_t size = nondet_size();
    if (GP100_FlashStorageAddressAllowed(address, size))
    {
        __CPROVER_assert(size != 0u && (in_store(address, size) ||
                                       (address >= SPEC_USER_START && (uint64_t)address + size <= SPEC_DEVICE_RECORD)),
                         "LIST: an allowed area lies fully inside the user data or the storage for loops");
    }
}
