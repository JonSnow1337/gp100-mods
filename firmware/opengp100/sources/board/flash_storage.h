#ifndef GP100_FLASH_STORAGE_H
#define GP100_FLASH_STORAGE_H

#include "storage/factory_reset_plan.h"
#include "storage/flash_update.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GP100_FLASH_FACTORY_RESET_STEPS \
    GP100_FACTORY_RESET_SECTOR_STEPS

typedef enum
{
    kGP100_FlashFactoryResetIdle = 0,
    kGP100_FlashFactoryResetProgress,
    kGP100_FlashFactoryResetComplete,
    kGP100_FlashFactoryResetError
} gp100_flash_factory_reset_result_t;

typedef struct
{
    bool initialized;
    uint32_t erase_count;
    uint32_t program_count;
    uint32_t rejected_operations;
    uint32_t failed_operations;
    uint32_t last_address;
    int32_t last_rom_status;
    size_t factory_reset_completed_steps;
    bool factory_reset_active;
} gp100_flash_storage_status_t;

/* Initializes the RT1052 ROM FlexSPI NOR driver from the exact boot FCB and
 * returns hooks suitable for GP100_ApplicationSetFlashHooks(). */
bool GP100_FlashStorageInitialize(gp100_flash_update_hooks_t *hooks);

/* The backend deliberately admits only whole sectors that contain recovered
 * user-mutable data. This helper is public for diagnostics and policy tests. */
bool GP100_FlashStorageAddressAllowed(uint32_t address, size_t size);

/* The front-panel reset uses the recovered 167-sector sequence.
 * A full user reset also clears user amp blobs and expression calibration. */
bool GP100_FlashStorageFactoryResetAddress(size_t step, uint32_t *address);
const uint8_t *GP100_FlashStorageUserSector(size_t index);
bool GP100_FlashStorageRestoreUserSector(size_t index, const uint8_t *data);
bool GP100_FlashStorageFactoryResetBegin(bool fullUserReset);
/* Erase Valeton's device record so that the bootloader starts recovery at the next reset (its own firmware does the
 * same). Only for entering recovery; the updater has saved the record first and writes it back. */
bool GP100_FlashStorageEraseDeviceRecord(void);
gp100_flash_factory_reset_result_t GP100_FlashStorageFactoryResetService(
    size_t *completedSteps);

const gp100_flash_storage_status_t *GP100_FlashStorageStatus(void);

#endif
