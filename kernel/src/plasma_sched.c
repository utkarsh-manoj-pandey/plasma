/*
 * Plasma RTOS — O(1) CLZ Bitmap Scheduler, Critical Sections & Tickless Idle
 * SPDX-License-Identifier: Apache-2.0
 */
#include "plasma_kernel.h"
#include "plasma_arch.h"
#include "plasma_timer.h"

plasma_tcb_t  g_plasma_tcbs[PLASMA_MAX_TASKS];
plasma_tcb_t *g_plasma_current_tcb = NULL;
plasma_tcb_t *g_plasma_idle_tcb = NULL;
uint32_t      g_plasma_ready_bitmap = 0u;
uint32_t      g_plasma_rr_cursor[PLASMA_NUM_PRIORITIES];
uint64_t      g_plasma_ticks = 0ULL;
uint32_t      g_plasma_tick_cycles = 50000u;
uint32_t      g_plasma_ctx_switches = 0u;
uint32_t      g_plasma_idle_entries = 0u;

static void plasma_idle_entry_stub(void *arg) {
    (void)arg;
    while (1) {
        plasma_idle_step(plasma_arch_time_get());
    }
}

int plasma_highest_prio(uint32_t ready_bitmap) {
    if (ready_bitmap == 0u) {
        return -1;
    }
    return (int)(31u - plasma_arch_clz32(ready_bitmap));
}

void plasma_sched_sync_prio_bit(uint8_t prio) {
    uint32_t i;
    bool has_ready = false;
    uint32_t bit = 1u << (prio & 31u);

    for (i = 0u; i < PLASMA_MAX_TASKS; i++) {
        if (((g_plasma_tcbs[i].state == PLASMA_TASK_READY) ||
             (g_plasma_tcbs[i].state == PLASMA_TASK_RUNNING)) &&
            (g_plasma_tcbs[i].priority == (uint32_t)prio)) {
            has_ready = true;
            break;
        }
    }
    if (has_ready) {
        g_plasma_ready_bitmap |= bit;
    } else {
        g_plasma_ready_bitmap &= ~bit;
    }
}

plasma_status_t plasma_kernel_init(uint32_t tick_cycles) {
    uint32_t i;
    static uint8_t idle_kstack[512];

    for (i = 0u; i < PLASMA_MAX_TASKS; i++) {
        g_plasma_tcbs[i].state = PLASMA_TASK_FREE;
        g_plasma_tcbs[i].task_id = i;
    }
    plasma_timer_subsystem_init();
    for (i = 0u; i < PLASMA_NUM_PRIORITIES; i++) {
        g_plasma_rr_cursor[i] = PLASMA_MAX_TASKS - 1u;
    }
    g_plasma_current_tcb = NULL;
    g_plasma_idle_tcb = NULL;
    g_plasma_ready_bitmap = 0u;
    g_plasma_ticks = 0ULL;
    g_plasma_ctx_switches = 0u;
    g_plasma_idle_entries = 0u;
    g_plasma_tick_cycles = (tick_cycles != 0u) ? tick_cycles : 50000u;

    return plasma_task_create(&g_plasma_idle_tcb,
                              plasma_idle_entry_stub,
                              NULL,
                              PLASMA_IDLE_PRIORITY,
                              0u,
                              0u,
                              (uint32_t)(uintptr_t)(idle_kstack + sizeof(idle_kstack)),
                              PLASMA_TASK_FLAG_KERNEL);
}

plasma_tcb_t *plasma_sched_pick_next(void) {
    int top_prio = plasma_highest_prio(g_plasma_ready_bitmap);
    uint32_t step;
    uint32_t start;

    if (top_prio < 0) {
        return g_plasma_idle_tcb;
    }

    start = g_plasma_rr_cursor[top_prio];
    for (step = 1u; step <= PLASMA_MAX_TASKS; step++) {
        uint32_t idx = (start + step) % PLASMA_MAX_TASKS;
        plasma_tcb_t *cand = &g_plasma_tcbs[idx];
        if ((cand->state == PLASMA_TASK_READY) && (cand->priority == (uint32_t)top_prio)) {
            g_plasma_rr_cursor[top_prio] = idx;
            return cand;
        }
    }
    return g_plasma_idle_tcb;
}

plasma_tcb_t *plasma_sched_start_selection(void) {
    plasma_tcb_t *first = plasma_sched_pick_next();
    if (first != NULL) {
        first->state = PLASMA_TASK_RUNNING;
        g_plasma_current_tcb = first;
        plasma_mpu_apply_task_regions(first->mpu_base3, first->mpu_limit3,
                                      first->mpu_base4, first->mpu_limit4,
                                      false, 0u, 0u);
        plasma_arch_timer_program_next(plasma_arch_time_get() + (uint64_t)g_plasma_tick_cycles);
        plasma_arch_csr_set(MS32_CSR_IRQ_EN, (1u << MS32_IRQ_TIMER) | (1u << MS32_IRQ_SW) | (1u << MS32_IRQ_HIL_LINK));
    }
    return first;
}

void plasma_sched_tick(void) {
    uint32_t i;
    g_plasma_ticks++;
    plasma_arch_timer_program_next(plasma_arch_time_get() + (uint64_t)g_plasma_tick_cycles);

    if (g_plasma_current_tcb != NULL) {
        g_plasma_current_tcb->run_ticks++;
    }

    for (i = 0u; i < PLASMA_MAX_TASKS; i++) {
        if (g_plasma_tcbs[i].state == PLASMA_TASK_SLEEPING) {
            uint64_t wake = ((uint64_t)g_plasma_tcbs[i].wake_tick_hi << 32) |
                            (uint64_t)g_plasma_tcbs[i].wake_tick_lo;
            if (g_plasma_ticks >= wake) {
                g_plasma_tcbs[i].state = PLASMA_TASK_READY;
                g_plasma_ready_bitmap |= (1u << (g_plasma_tcbs[i].priority & 31u));
            }
        }
    }
    (void)plasma_timer_process_tick(g_plasma_ticks);
    plasma_arch_trigger_pendsv();
}

plasma_tcb_t *plasma_sched_switch(uint32_t saved_frame_sp) {
    plasma_tcb_t *next;
    plasma_arch_clear_pendsv();

    if (g_plasma_current_tcb != NULL) {
        g_plasma_current_tcb->kstack_sp = saved_frame_sp;
        if (g_plasma_current_tcb->state == PLASMA_TASK_RUNNING) {
            g_plasma_current_tcb->state = PLASMA_TASK_READY;
            g_plasma_ready_bitmap |= (1u << (g_plasma_current_tcb->priority & 31u));
        }
    }

    next = plasma_sched_pick_next();
    if (next == NULL) {
        next = g_plasma_idle_tcb;
    }
    if (next != g_plasma_current_tcb) {
        g_plasma_ctx_switches++;
    }
    next->state = PLASMA_TASK_RUNNING;
    g_plasma_current_tcb = next;
    plasma_mpu_apply_task_regions(next->mpu_base3, next->mpu_limit3,
                                  next->mpu_base4, next->mpu_limit4,
                                  false, 0u, 0u);
    return next;
}

void plasma_sleep_ticks(uint32_t ticks) {
    uint32_t tok = plasma_critical_enter();
    if (g_plasma_current_tcb != NULL) {
        if (ticks == 0u) {
            (void)plasma_timer_process_tick(g_plasma_ticks);
    plasma_arch_trigger_pendsv();
        } else {
            uint64_t wake = g_plasma_ticks + (uint64_t)ticks;
            g_plasma_current_tcb->wake_tick_lo = (uint32_t)(wake & 0xFFFFFFFFu);
            g_plasma_current_tcb->wake_tick_hi = (uint32_t)(wake >> 32);
            g_plasma_current_tcb->state = PLASMA_TASK_SLEEPING;
            plasma_sched_sync_prio_bit((uint8_t)g_plasma_current_tcb->priority);
            (void)plasma_timer_process_tick(g_plasma_ticks);
    plasma_arch_trigger_pendsv();
        }
    }
    plasma_critical_exit(tok);
}

void plasma_yield(void) {
    (void)plasma_timer_process_tick(g_plasma_ticks);
    plasma_arch_trigger_pendsv();
}

uint64_t plasma_get_ticks(void) {
    return g_plasma_ticks;
}

uint64_t plasma_tickless_next_wakeup_cycle(uint64_t now_cycles) {
    uint64_t min_ticks_delta = 0xFFFFFFFFFFFFFFFFULL;
    uint32_t i;

    for (i = 0u; i < PLASMA_MAX_TASKS; i++) {
        if (g_plasma_tcbs[i].state == PLASMA_TASK_SLEEPING) {
            uint64_t wake = ((uint64_t)g_plasma_tcbs[i].wake_tick_hi << 32) |
                            (uint64_t)g_plasma_tcbs[i].wake_tick_lo;
            uint64_t delta = (wake > g_plasma_ticks) ? (wake - g_plasma_ticks) : 1ULL;
            if (delta < min_ticks_delta) {
                min_ticks_delta = delta;
            }
        }
    }

    {
        uint64_t tmr_deadline = plasma_timer_earliest_deadline(g_plasma_ticks);
        if (tmr_deadline != 0xFFFFFFFFFFFFFFFFULL) {
            uint64_t tmr_delta = (tmr_deadline > g_plasma_ticks) ? (tmr_deadline - g_plasma_ticks) : 1ULL;
            if (tmr_delta < min_ticks_delta) {
                min_ticks_delta = tmr_delta;
            }
        }
    }

    if (min_ticks_delta == 0xFFFFFFFFFFFFFFFFULL) {
        return now_cycles + (uint64_t)g_plasma_tick_cycles;
    }
    return now_cycles + (min_ticks_delta * (uint64_t)g_plasma_tick_cycles);
}

void plasma_idle_step(uint64_t now_cycles) {
    uint64_t wake_cycle = plasma_tickless_next_wakeup_cycle(now_cycles);
    g_plasma_idle_entries++;
    plasma_arch_timer_program_next(wake_cycle);
    plasma_arch_csr_set(MS32_CSR_PSW, MS32_PSW_IE);
    plasma_arch_wfi();
}

uint32_t plasma_critical_enter(void) {
    return plasma_arch_irq_mask_to(PLASMA_KERNEL_PRIO_CEILING);
}

void plasma_critical_exit(uint32_t token) {
    plasma_arch_irq_restore(token);
}

plasma_tcb_t *plasma_get_current_tcb(void) {
    return g_plasma_current_tcb;
}

plasma_tcb_t *plasma_get_tcb_by_id(uint32_t task_id) {
    if (task_id >= PLASMA_MAX_TASKS) {
        return NULL;
    }
    return &g_plasma_tcbs[task_id];
}

plasma_sched_stats_t plasma_sched_get_stats(void) {
    plasma_sched_stats_t st;
    uint32_t i;
    st.total_ticks = g_plasma_ticks;
    st.context_switches = g_plasma_ctx_switches;
    st.ready_bitmap = g_plasma_ready_bitmap;
    st.current_task_id = (g_plasma_current_tcb != NULL) ? g_plasma_current_tcb->task_id : 0xFFFFFFFFu;
    st.idle_entries = g_plasma_idle_entries;
    st.active_tasks = 0u;
    for (i = 0u; i < PLASMA_MAX_TASKS; i++) {
        if ((g_plasma_tcbs[i].state != PLASMA_TASK_FREE) &&
            (g_plasma_tcbs[i].state != PLASMA_TASK_DEAD)) {
            st.active_tasks++;
        }
    }
    return st;
}
