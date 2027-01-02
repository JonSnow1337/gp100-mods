#ifndef GP100_BOARD_H
#define GP100_BOARD_H

#include <stdbool.h>
#include <stdint.h>

#include "fsl_common.h"

#define BOARD_NAME "Valeton GP-100"
#ifndef BOARD_FLASH_SIZE
#define BOARD_FLASH_SIZE 0x00800000u
#endif
#define BOARD_SDRAM_BASE 0x80000000u
#define BOARD_SDRAM_SIZE 0x02000000u
#define BOARD_XTAL0_CLK_HZ 24000000u
#define BOARD_XTAL32K_CLK_HZ 32768u

#if defined(__GNUC__)
#define GP100_SDRAM_BSS_SECTION_ALIGN(var, alignment) \
    var __attribute__((section(".sdram_bss"), aligned(alignment)))
#define GP100_SDRAM_NOINIT_SECTION_ALIGN(var, alignment) \
    var __attribute__((section(".sdram_noinit"), aligned(alignment)))
#else
#error "Define GP100 SDRAM section attributes for this compiler"
#endif

enum
{
    kGP100_InitClocks      = 1u << 0,
    kGP100_InitPins        = 1u << 1,
    kGP100_InitGpio        = 1u << 2,
    kGP100_InitDma         = 1u << 3,
    kGP100_InitAdc         = 1u << 4,
    kGP100_InitI2c         = 1u << 5,
    kGP100_InitMidiUart    = 1u << 6,
    kGP100_InitPanelSpi    = 1u << 7,
    kGP100_InitSai         = 1u << 8,
    kGP100_InitTimers      = 1u << 9,
    kGP100_InitSdramTested = 1u << 10,
    kGP100_InitAnalogAcquisition = 1u << 11,
    kGP100_InitControlInput = 1u << 12,
    kGP100_InitAudioTransport = 1u << 14,
    kGP100_InitRhythmClock = 1u << 15,
    kGP100_InitDisplayTransport = 1u << 16,
    kGP100_InitApplication = 1u << 17,
    kGP100_InitUsbDevice = 1u << 18,
    kGP100_InitFlashStorage = 1u << 19,
};

typedef struct
{
    uint32_t magic;
    uint32_t abi_version;
    uint32_t initialized;
    uint32_t core_clock_hz;
    uint32_t ahb_clock_hz;
    uint32_t ipg_clock_hz;
    uint32_t semc_clock_hz;
    uint32_t sai1_clock_hz;
    uint32_t lpspi_clock_hz;
    uint32_t gpio1_snapshot;
    uint32_t gpio3_snapshot;
    uint32_t milliseconds;
    uint32_t peripheral_errors;
    uint32_t fault;
    uint32_t alive_ms;          /* when the main loop last came round, or the flash finished an operation */
    uint32_t crashes;           /* restarts after a crash since the pedal has power, see GP100_Crashed */
    uint32_t crash_place;       /* of the last one: the address of the code, or GP100_CRASH_* */
    uint32_t stack_free;        /* bytes of the stack never used since the start (main.c), 0 = not measured */
} gp100_board_state_t;

extern volatile gp100_board_state_t g_gp100_board_state;

/* A fault, or a main loop that hangs (SysTick_Handler): restart, so that the pedal plays again after some seconds. After
 * GP100_CRASH_LIMIT of them within the first minute of each start the pedal stops instead. */
#define GP100_CRASH_LIMIT 3u
#define GP100_CRASH_HUNG 1u         /* the main loop did not come round */
#define GP100_CRASH_STACK 2u        /* the stack was too deep to tell where */
void GP100_Crashed(uint32_t place) __attribute__((noreturn));

void BOARD_ConfigMPU(void);
/* The registers that erase and write the flash. Closed, any access to them stops the CPU, so a bug elsewhere cannot start an erase.
 * Reading the flash and running code from it is not affected. Only board/flash_storage.c opens them, for one operation at a time. */
void BOARD_SetFlashControllerOpen(bool open);
void BOARD_InitBootClocks(void);
void BOARD_InitBootPins(void);
bool BOARD_TestSdram(void);
/* Unpack the code of the SDRAM and the ITCM. Until it has returned true nothing of either may be called, memcpy and memset (ITCM)
 * included, also not from an interrupt. False: the flash is damaged. */
bool BOARD_LoadCode(void);
/* After it a write into the code in the ITCM (address 0 on, so NULL too) is a fault. */
void BOARD_ProtectCode(void);
/* Start Valeton's updater from flash, for when BOARD_LoadCode failed. */
void BOARD_RecoverWithoutCode(void) __attribute__((noreturn));
void BOARD_InitSdramSections(void);

#endif
