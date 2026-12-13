; =============================================================================
; Plasma RTOS Board Constants — Sipeed Tang Primer 25K Dock (GW5A-LV25MG121)
; SPDX-License-Identifier: Apache-2.0
; =============================================================================
.equ BOARD_ITCM_BASE,        0x10000000
.equ BOARD_ITCM_SIZE,        0x00018000     ; 96 KB True Dual-Port B-SRAM
.equ BOARD_ITCM_END,         0x10018000
.equ BOARD_DEFAULT_CLK_HZ,   50000000       ; 50 MHz fallback (SYSCTRL preferred)
.equ BOARD_CONSOLE_BAUD,     115200
.equ BOARD_XIP_PRIMARY,      0x30200000     ; Primary MS32X Flash partition
.equ BOARD_XIP_RECOVERY,     0x30300000     ; Fallback MS32X Flash partition
.equ BOARD_HAS_HIL_LINK,     1
