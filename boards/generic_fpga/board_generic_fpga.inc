; =============================================================================
; Plasma RTOS Board Constants — Generic FPGA Target (Wishbone B4 / AXI4-Lite)
; Portable 64 KB TCM baseline; scales automatically from SYSCTRL.SOC_CAPABILITY
; SPDX-License-Identifier: Apache-2.0
; =============================================================================
.equ BOARD_ITCM_BASE,        0x10000000
.equ BOARD_ITCM_SIZE,        0x00010000     ; Conservative 64 KB TCM baseline
.equ BOARD_ITCM_END,         0x10010000
.equ BOARD_DEFAULT_CLK_HZ,   50000000
.equ BOARD_CONSOLE_BAUD,     115200
.equ BOARD_EXT_BUS_BASE,     0xE0000000
.equ BOARD_EXT_MMIO_BASE,    0xF0010000
.equ BOARD_HAS_HIL_LINK,     1
