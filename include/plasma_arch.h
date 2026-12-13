/*
 * Plasma RTOS — Portable Hardware Abstraction Interface
 * Unifies Manuscript-32 (MS32) + Nucleus SoC target with Host Native Verification HAL.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_ARCH_H
#define PLASMA_ARCH_H

#include "plasma_types.h"

#ifdef PLASMA_HOST_SIM
#include "../arch/host_sim/plasma_host_hal.h"
#else
#include "../arch/ms32/include/ms32_csr.h"
#include "../arch/ms32/include/ms32_abi.h"
#include "../arch/ms32/include/ms32_intrinsics.h"
#include "../arch/ms32/include/nucleus_mmap.h"
#endif

struct plasma_tcb;

/* CSR & Privilege Operations */
uint32_t plasma_arch_csr_read(uint16_t csr_addr);
void     plasma_arch_csr_write(uint16_t csr_addr, uint32_t value);
void     plasma_arch_csr_set(uint16_t csr_addr, uint32_t mask);
void     plasma_arch_csr_clear(uint16_t csr_addr, uint32_t mask);

/* Critical Section via CLIC PSW.PRIO_THRESH (keeps high-prio safety IRQs live) */
uint32_t plasma_arch_irq_mask_to(uint8_t ceiling_prio);
void     plasma_arch_irq_restore(uint32_t saved_psw);
void     plasma_arch_trigger_pendsv(void);
void     plasma_arch_clear_pendsv(void);

/* 64-bit Monotonic Timer & Tickless WFI */
uint64_t plasma_arch_time_get(void);
void     plasma_arch_timer_program_next(uint64_t next_tick);
void     plasma_arch_wfi(void);

/* Hardware MPU Programming */
void     plasma_arch_mpu_write_region(uint8_t region_idx, uint32_t base_reg, uint32_t limit_reg);
void     plasma_arch_mpu_read_region(uint8_t region_idx, uint32_t *out_base, uint32_t *out_limit);
void     plasma_arch_mpu_inv(void);

/* O(1) Bitmanip & Atomic Primitives */
uint32_t plasma_arch_clz32(uint32_t val);
uint32_t plasma_arch_amo_swap(volatile uint32_t *addr, uint32_t val);
uint32_t plasma_arch_amo_add(volatile uint32_t *addr, uint32_t val);
uint32_t plasma_arch_lr_w(volatile uint32_t *addr);
uint32_t plasma_arch_sc_w(volatile uint32_t *addr, uint32_t val);

/* MMIO Register Accessors */
uint32_t plasma_arch_mmio_read32(uint32_t addr);
void     plasma_arch_mmio_write32(uint32_t addr, uint32_t val);

/* Task Frame Initialization (144-byte MS32-EABI frame) */
void     plasma_arch_init_task(struct plasma_tcb *tcb, void (*entry)(void *), void *arg,
                               uint32_t user_stack_top, uint32_t kernel_stack_top, uint32_t flags);

#endif /* PLASMA_ARCH_H */
