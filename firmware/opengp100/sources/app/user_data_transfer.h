#ifndef GP100_USER_DATA_TRANSFER_H
#define GP100_USER_DATA_TRANSFER_H

#include "protocol/midi/sysex/vendor_sysex.h"

bool GP100_UserDataTransferAddress(uint32_t address);
bool GP100_UserDataTransferHandle(const gp100_sysex_view_t *request, bool ready,
    uint8_t *response, size_t *responseSize);
bool GP100_UserDataTransferActive(void);
bool GP100_UserDataTransferApplying(void);
void GP100_UserDataTransferApply(uint8_t *response, size_t *responseSize);
bool GP100_UserDataTransferTakeReboot(bool usbResponseDrained);

#endif
