/*
 * Plasma RTOS Board Support Configuration — Sipeed Tang Primer 25K Dock (GW5A-LV25)
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_BOARD_TANG_PRIMER_25K_H
#define PLASMA_BOARD_TANG_PRIMER_25K_H

#define PLASMA_BOARD_NAME           "Sipeed Tang Primer 25K Dock (GW5A-LV25MG121)"
#define PLASMA_ARCH_NAME            "Manuscript-32 (MS32IMAB_Zfx)"
#define PLASMA_SOC_NAME             "Nucleus Single-Chip CPU SoC"

/* Primary Memory Map (matches nucleus_tang_primer_25k.ld) */
#define PLASMA_BOOT_ROM_BASE        0x00000000u
#define PLASMA_BOOT_ROM_SIZE        (16u * 1024u)
#define PLASMA_ITCM_BASE            0x10000000u
#define PLASMA_ITCM_SIZE            (96u * 1024u)   /* 48 x 18Kb GW5A B-SRAM */
#define PLASMA_SDRAM_BASE           0x20000000u
#define PLASMA_SDRAM_SIZE           (32u * 1024u * 1024u)
#define PLASMA_XIP_FLASH_BASE       0x30000000u
#define PLASMA_XIP_PRIMARY_SLOT     0x30200000u     /* Offset 0x200000: Primary MS32X RTOS slot */
#define PLASMA_XIP_RECOVERY_SLOT    0x30300000u     /* Offset 0x300000: Golden Recovery slot */

/* Clocking & Console Defaults (overridden dynamically at runtime via SYSCTRL.CLK_FREQ_HZ) */
#define PLASMA_DEFAULT_CLK_HZ       50000000u
#define PLASMA_CONSOLE_BAUD         115200u
#define PLASMA_RTOS_TICK_HZ         1000u           /* 1 ms deterministic SysTick */

/* On-board Dock Peripherals & Dual-Board PMOD1 HIL Strapping */
#define PLASMA_BOARD_HAS_HIL_LINK   1
#define PLASMA_BOARD_HAS_FLASH_XIP  1
#define PLASMA_BOARD_HAS_WDT        1
#define PLASMA_BOARD_HAS_PWM        1
#define PLASMA_BOARD_HAS_CRC_TRNG   1
#define PLASMA_LED_HEARTBEAT_PWM_CH 0u              /* XOR'd onto Tang Primer 25K E8 LED */
#define PLASMA_GPIO_BTN_S2_BIT      0u              /* S2 User Button (H10) */
#define PLASMA_GPIO_PMOD2_MASK      0x1Eu           /* GPIO[4:1] on PMOD2 */

#endif /* PLASMA_BOARD_TANG_PRIMER_25K_H */
