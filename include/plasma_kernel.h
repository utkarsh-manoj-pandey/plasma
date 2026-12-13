/*
 * Plasma RTOS — Core Kernel, Task Management & O(1) CLZ Scheduler API
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_KERNEL_H
#define PLASMA_KERNEL_H

#include "plasma_config.h"
#include "plasma_types.h"
#include "plasma_mpu.h"

/*
 * 64-byte Task Control Block (ABI-identical to kernel/asm/plasma_sched.s):
 *   kstack_sp MUST remain at byte offset 0 for trap_entry.s!
 */
typedef struct plasma_tcb {
    uint32_t kstack_sp;      /* +0x00: Saved 144-byte MS32-EABI frame SP */
    uint32_t kstack_top;     /* +0x04: Kernel stack ceiling (for CSR_KSP) */
    uint32_t priority;       /* +0x08: 0 (Idle) .. 31 (Highest) */
    uint32_t state;          /* +0x0C: plasma_task_state_t */
    uint32_t wake_tick_lo;   /* +0x10: 64-bit wakeup tick low word */
    uint32_t wake_tick_hi;   /* +0x14: 64-bit wakeup tick high word */
    uint32_t mpu_base3;      /* +0x18: Dynamic User Stack MPU_BASE3 */
    uint32_t mpu_limit3;     /* +0x1C: Dynamic User Stack MPU_LIMIT3 */
    uint32_t mpu_base4;      /* +0x20: Dynamic User Data MPU_BASE4 */
    uint32_t mpu_limit4;     /* +0x24: Dynamic User Data MPU_LIMIT4 */
    uint32_t entry_addr;     /* +0x28: Initial entry PC (for fault restart) */
    uint32_t usp_init;       /* +0x2C: Initial 16B-aligned User SP */
    uint32_t fault_count;    /* +0x30: Isolated MPU fault counter */
    uint32_t run_ticks;      /* +0x34: Total ticks executed */
    uint32_t task_id;        /* +0x38: Slot ID 0 .. PLASMA_MAX_TASKS-1 */
    uint32_t flags;          /* +0x3C: Task privilege / IPC capability flags */
} plasma_tcb_t;

PLASMA_STATIC_ASSERT(sizeof(plasma_tcb_t) == 64u, tcb_must_be_64_bytes);
PLASMA_STATIC_ASSERT(offsetof(plasma_tcb_t, kstack_sp) == 0u, kstack_sp_must_be_offset_0);
PLASMA_STATIC_ASSERT(offsetof(plasma_tcb_t, mpu_base3) == 24u, mpu_base3_offset);
PLASMA_STATIC_ASSERT(offsetof(plasma_tcb_t, task_id) == 56u, task_id_offset);

typedef struct plasma_sched_stats {
    uint64_t total_ticks;
    uint32_t context_switches;
    uint32_t ready_bitmap;
    uint32_t current_task_id;
    uint32_t active_tasks;
    uint32_t idle_entries;
} plasma_sched_stats_t;

/* O(1) Priority Selection */
int             plasma_highest_prio(uint32_t ready_bitmap);

/* Kernel Lifecycle & Task Control */
plasma_status_t plasma_kernel_init(uint32_t tick_cycles);
plasma_status_t plasma_task_create(plasma_tcb_t **out_tcb,
                                   void (*entry)(void *),
                                   void *arg,
                                   uint8_t priority,
                                   uint32_t user_stack_base,
                                   uint32_t user_stack_bytes,
                                   uint32_t kernel_stack_top,
                                   uint32_t flags);
plasma_status_t plasma_task_configure_data_mpu(plasma_tcb_t *tcb, uint32_t data_base, uint32_t size_bytes);
plasma_status_t plasma_task_set_priority(plasma_tcb_t *tcb, uint8_t new_priority);
plasma_status_t plasma_task_terminate(plasma_tcb_t *tcb);

/* Scheduling & Time Operations */
plasma_tcb_t   *plasma_sched_start_selection(void);
plasma_tcb_t   *plasma_sched_pick_next(void);
void            plasma_sched_tick(void);
plasma_tcb_t   *plasma_sched_switch(uint32_t saved_frame_sp);
void            plasma_sleep_ticks(uint32_t ticks);
void            plasma_yield(void);
uint64_t        plasma_get_ticks(void);
uint64_t        plasma_tickless_next_wakeup_cycle(uint64_t now_cycles);
void            plasma_idle_step(uint64_t now_cycles);

/* Critical Sections & Fault Isolation */
uint32_t        plasma_critical_enter(void);
void            plasma_critical_exit(uint32_t token);
plasma_tcb_t   *plasma_on_mpu_fault(uint32_t fault_addr, uint32_t mpu_cfg,
                                    uint32_t saved_frame_sp, plasma_fault_policy_t policy);
plasma_tcb_t   *plasma_get_current_tcb(void);
plasma_tcb_t   *plasma_get_tcb_by_id(uint32_t task_id);
plasma_sched_stats_t plasma_sched_get_stats(void);

#endif /* PLASMA_KERNEL_H */
