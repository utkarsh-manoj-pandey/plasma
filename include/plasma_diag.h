/*
 * Plasma RTOS — Task Stack Watermark Diagnostics, Cycle Profiling & Crash Snapshot
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_DIAG_H
#define PLASMA_DIAG_H

#include "plasma_types.h"
#include "plasma_kernel.h"

typedef struct plasma_task_diag {
    uint32_t task_id;
    uint32_t priority;
    uint32_t state;
    uint32_t run_ticks;
    uint32_t fault_count;
    uint32_t stack_bytes_total;
    uint32_t stack_bytes_used_hwm;
    uint32_t stack_free_bytes;
} plasma_task_diag_t;

void            plasma_diag_paint_stack(void *stack_base, uint32_t size_bytes);
uint32_t        plasma_diag_measure_stack_used(const void *stack_base, uint32_t size_bytes);
plasma_status_t plasma_diag_get_task_info(uint32_t task_id,
                                          const void *stack_base,
                                          uint32_t stack_bytes,
                                          plasma_task_diag_t *out_diag);
uint64_t        plasma_diag_read_cycles(void);
uint64_t        plasma_diag_read_instret(void);
uint32_t        plasma_diag_compute_ipc_x100(uint64_t delta_instret, uint64_t delta_cycles);

#endif /* PLASMA_DIAG_H */
