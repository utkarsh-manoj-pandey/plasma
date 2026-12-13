/*
 * Plasma RTOS — Global Compile-Time Configuration
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_CONFIG_H
#define PLASMA_CONFIG_H

#define PLASMA_VERSION_MAJOR        0u
#define PLASMA_VERSION_MINOR        2u
#define PLASMA_VERSION_PATCH        0u
#define PLASMA_VERSION_STR          "0.2.0-industrial"

/* Scheduler & Task Pool Limits */
#define PLASMA_MAX_TASKS            16u
#define PLASMA_MAX_TIMERS           16u
#define PLASMA_NUM_PRIORITIES       32u
#define PLASMA_IDLE_PRIORITY        0u
#define PLASMA_DEFAULT_QUANTUM      4u
#define PLASMA_STACK_CANARY_WORD    0xA55AA55Au

/* CLIC Priority Architecture (higher numerical priority wins) */
#define PLASMA_IRQ_PRIO_PENDSV      1u
#define PLASMA_IRQ_PRIO_SYSTICK     4u
#define PLASMA_IRQ_PRIO_UART0       5u
#define PLASMA_IRQ_PRIO_PERIPH      6u
#define PLASMA_IRQ_PRIO_DMA0        7u
#define PLASMA_IRQ_PRIO_HIL_LINK    8u
#define PLASMA_IRQ_PRIO_WDT_PREWARN 15u
#define PLASMA_KERNEL_PRIO_CEILING  5u

/* Timing Defaults (overridden at runtime via SYSCTRL.CLK_FREQ_HZ) */
#define PLASMA_DEFAULT_CLK_HZ       50000000u
#define PLASMA_DEFAULT_TICK_HZ      1000u
#define PLASMA_DEFAULT_BAUD         115200u

/* SPI NOR Flash Safe User Partition (Tang Primer 25K 8 MB Flash) */
#define PLASMA_FLASH_USER_OFFSET    0x00400000u  /* >= 4 MB: Bitstream(0..2M) & Boot(2..4M) protected */
#define PLASMA_FLASH_TOTAL_BYTES    0x00800000u
#define PLASMA_FLASH_SECTOR_BYTES   4096u

/* Subsystem Feature Toggles */
#define PLASMA_ENABLE_MPU           1
#define PLASMA_ENABLE_LAZY_FPU      1
#define PLASMA_ENABLE_PI_MUTEX      1
#define PLASMA_ENABLE_WDT_SAFETY    1
#define PLASMA_ENABLE_SHELL         1

#endif /* PLASMA_CONFIG_H */
