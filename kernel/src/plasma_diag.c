/*
 * Plasma RTOS — Stack High-Water Mark Diagnostics & Cycle Profiling
 * SPDX-License-Identifier: Apache-2.0
 */
#include "plasma_diag.h"
#include "plasma_arch.h"

void plasma_diag_paint_stack(void *stack_base, uint32_t size_bytes) {
    uint32_t *words = (uint32_t *)stack_base;
    uint32_t count = size_bytes / 4u;
    uint32_t i;
    if (words == NULL) {
        return;
    }
    for (i = 0u; i < count; i++) {
        words[i] = PLASMA_STACK_CANARY_WORD;
    }
}

uint32_t plasma_diag_measure_stack_used(const void *stack_base, uint32_t size_bytes) {
    const uint32_t *words = (const uint32_t *)stack_base;
    uint32_t count = size_bytes / 4u;
    uint32_t untouched = 0u;
    uint32_t i;
    if ((words == NULL) || (count == 0u)) {
        return 0u;
    }
    /* Downward-growing stack: count untouched canary words starting from lowest address */
    for (i = 0u; i < count; i++) {
        if (words[i] != PLASMA_STACK_CANARY_WORD) {
            break;
        }
        untouched++;
    }
    return size_bytes - (untouched * 4u);
}

plasma_status_t plasma_diag_get_task_info(uint32_t task_id,
                                          const void *stack_base,
                                          uint32_t stack_bytes,
                                          plasma_task_diag_t *out_diag) {
    plasma_tcb_t *tcb = plasma_get_tcb_by_id(task_id);
    uint32_t used;
    if ((tcb == NULL) || (out_diag == NULL) || (tcb->state == PLASMA_TASK_FREE)) {
        return PLASMA_ERR_INVAL;
    }

    used = (stack_base != NULL) ? plasma_diag_measure_stack_used(stack_base, stack_bytes) : 0u;
    out_diag->task_id = tcb->task_id;
    out_diag->priority = tcb->priority;
    out_diag->state = tcb->state;
    out_diag->run_ticks = tcb->run_ticks;
    out_diag->fault_count = tcb->fault_count;
    out_diag->stack_bytes_total = stack_bytes;
    out_diag->stack_bytes_used_hwm = used;
    out_diag->stack_free_bytes = (stack_bytes >= used) ? (stack_bytes - used) : 0u;
    return PLASMA_OK;
}

uint64_t plasma_diag_read_cycles(void) {
    uint32_t hi1, lo, hi2;
    do {
        hi1 = plasma_arch_csr_read(MS32_CSR_CYCLEH);
        lo  = plasma_arch_csr_read(MS32_CSR_CYCLE);
        hi2 = plasma_arch_csr_read(MS32_CSR_CYCLEH);
    } while (hi1 != hi2);
    return ((uint64_t)hi1 << 32) | (uint64_t)lo;
}

uint64_t plasma_diag_read_instret(void) {
    uint32_t hi1, lo, hi2;
    do {
        hi1 = plasma_arch_csr_read(MS32_CSR_INSTRETH);
        lo  = plasma_arch_csr_read(MS32_CSR_INSTRET);
        hi2 = plasma_arch_csr_read(MS32_CSR_INSTRETH);
    } while (hi1 != hi2);
    return ((uint64_t)hi1 << 32) | (uint64_t)lo;
}

uint32_t plasma_diag_compute_ipc_x100(uint64_t delta_instret, uint64_t delta_cycles) {
    if (delta_cycles == 0ULL) {
        return 0u;
    }
    return (uint32_t)((delta_instret * 100ULL) / delta_cycles);
}
