#include "stock_recovery.h"

.syntax unified
.thumb

/* Valeton copies this section to ITCM at zero and calls its second word. */
.section .stock_slot_entry, "ax", %progbits
.balign 4
stock_slot_vectors:
    .word __StackTop
    .word stock_slot_reset - stock_slot_vectors + 1
stock_slot_reset:
    ldr r0, stock_slot_flash_entry
    ldr r1, stock_slot_sdk_entry
    bx r0
    .balign 4
stock_slot_flash_entry:
    .word stock_slot_flash_start
stock_slot_sdk_entry:
    .word Reset_Handler

/* Switch banks while executing in flash with no stack. Valeton's layout
 * gives all 16 banks to TCM. Our linker needs eight OCRAM banks for DMA
 * and four banks each for DTCM and ITCM. SDK startup then initializes RAM. */
.thumb_func
stock_slot_flash_start:
    cpsid i
    ldr r0, =0x400ac040                 /* IOMUXC_GPR_GPR16 */
    ldr r2, =0xffaa5555                  /* GPR17, 32 KiB per bank */
    str r2, [r0, #4]
    ldr r2, [r0]
    orr r2, r2, #4                       /* FLEXRAM_BANK_CFG_SEL */
    str r2, [r0]
    dsb
    isb
    bx r1
    .ltorg

/* The loader replaces both the ITCM code and SDRAM contents of OpenGP100.
 * Execute from flash, with the original loader stack above both images. */
.section .text.GP100_StockRecoveryJump, "ax", %progbits
.balign 4
.global GP100_StockRecoveryJump
.type GP100_StockRecoveryJump, %function
.thumb_func
GP100_StockRecoveryJump:
    ldr r0, =0x81f80800
    mov sp, r0
    ldr r0, =0x400ac040                 /* IOMUXC_GPR_GPR16 */
    ldr r2, =0xaaafffff                 /* Factory FlexRAM bank layout */
    str r2, [r0, #4]
    movs r2, #7
    str r2, [r0]
    dsb
    isb
    ldr r0, =GP100_STOCK_RECOVERY_HEADER
    ldr r2, =GP100_STOCK_BOOT_IMAGE
    blx r2
    b .
    .ltorg
.size GP100_StockRecoveryJump, . - GP100_StockRecoveryJump

/* Restore the stock reset-time FlexRAM selection before requesting reset.
 * The stack can move at this point, so use registers until the reset. */
.section .text.GP100_StockSlotSystemReset, "ax", %progbits
.balign 4
.global GP100_StockSlotSystemReset
.type GP100_StockSlotSystemReset, %function
.thumb_func
GP100_StockSlotSystemReset:
    ldr r0, =0x400ac040
    ldr r1, =0x00200003
    movs r2, #0
    strd r1, r2, [r0]
    dsb
    ldr r0, =0xe000ed0c
    ldr r1, =0x05fa0004
    str r1, [r0]
    dsb
    b .
    .ltorg
.size GP100_StockSlotSystemReset, . - GP100_StockSlotSystemReset
