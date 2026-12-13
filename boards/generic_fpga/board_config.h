/*
 * Plasma RTOS Board Support Configuration — Generic Portable FPGA Board
 * Works on any FPGA implementing Nucleus SoC via Wishbone B4 or AMBA AXI4-Lite
 * (AMD/Xilinx Artix-7 / Zynq, Lattice ECP5 / iCE40, Intel Cyclone V / 10).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_BOARD_GENERIC_FPGA_H
#define PLASMA_BOARD_GENERIC_FPGA_H

#define PLASMA_BOARD_NAME           "Generic FPGA Target (Nucleus Wishbone B4 / AXI4-Lite)"
#define PLASMA_ARCH_NAME            "Manuscript-32 (MS32IMAB_Zfx)"
#define PLASMA_SOC_NAME             "Nucleus Single-Chip CPU SoC"

/* Minimum portable memory floor (auto-expanded at boot from SYSCTRL.SOC_CAPABILITY) */
#define PLASMA_BOOT_ROM_BASE        0x00000000u
#define PLASMA_BOOT_ROM_SIZE        (16u * 1024u)
#define PLASMA_ITCM_BASE            0x10000000u
#define PLASMA_ITCM_SIZE            (64u * 1024u)   /* Conservative 64 KB floor (scales to 96 KB) */
#define PLASMA_EXT_BUS_BASE         0xE0000000u     /* Wishbone B4 / AXI4-Lite 256 MB expansion */
#define PLASMA_EXT_MMIO_BASE        0xF0010000u     /* Custom user IP window */

/* Clocking & Console Defaults (auto-detected via SYSCTRL.CLK_FREQ_HZ) */
#define PLASMA_DEFAULT_CLK_HZ       50000000u
#define PLASMA_CONSOLE_BAUD         115200u
#define PLASMA_RTOS_TICK_HZ         1000u

#define PLASMA_BOARD_HAS_HIL_LINK   1
#define PLASMA_BOARD_HAS_FLASH_XIP  1
#define PLASMA_BOARD_HAS_WDT        1
#define PLASMA_BOARD_HAS_PWM        1
#define PLASMA_BOARD_HAS_CRC_TRNG   1

#endif /* PLASMA_BOARD_GENERIC_FPGA_H */
