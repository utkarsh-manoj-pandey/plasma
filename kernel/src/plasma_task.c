/*
 * Plasma RTOS — Task Lifecycle, Dynamic Stack/MPU Layout & Fault Containment
 * SPDX-License-Identifier: Apache-2.0
 */
#include "../../include/plasma_kernel.h"
#include "../../include/plasma_arch.h"

extern plasma_tcb_t  g_plasma_tcbs[PLASMA_MAX_TASKS];
extern plasma_tcb_t *g_plasma_current_tcb;
extern uint32_t      g_plasma_ready_bitmap;

extern void plasma_sched_sync_prio_bit(uint8_t prio);

plasma_status_t plasma_task_create(plasma_tcb_t **out_tcb,
                                   void (*entry)(void *),
                                   void *arg,
                                   uint8_t priority,
                                   uint32_t user_stack_base,
                                   uint32_t user_stack_bytes,
                                   uint32_t kernel_stack_top,
                                   uint32_t flags) {
    uint32_t i;
    plasma_tcb_t *slot = NULL;
    uint32_t tok;

    if ((entry == NULL) || (priority >= PLASMA_NUM_PRIORITIES) || (kernel_stack_top == 0u)) {
        return PLASMA_ERR_INVAL;
    }

    tok = plasma_critical_enter();
    for (i = 0u; i < PLASMA_MAX_TASKS; i++) {
        if ((g_plasma_tcbs[i].state == PLASMA_TASK_FREE) ||
            (g_plasma_tcbs[i].state == PLASMA_TASK_DEAD)) {
            slot = &g_plasma_tcbs[i];
            slot->task_id = i;
            break;
        }
    }
    if (slot == NULL) {
        plasma_critical_exit(tok);
        return PLASMA_ERR_NOMEM;
    }

    slot->priority = (uint32_t)priority;
    slot->wake_tick_lo = 0u;
    slot->wake_tick_hi = 0u;
    slot->fault_count = 0u;
    slot->run_ticks = 0u;
    slot->mpu_base3 = 0u;
    slot->mpu_limit3 = 0u;
    slot->mpu_base4 = 0u;
    slot->mpu_limit4 = 0u;

    /* Reserve bottom 256 B of user stack as hardware MPU guard page when user stack >= 512 B */
    if ((flags & PLASMA_TASK_FLAG_KERNEL) == 0u) {
        uint32_t active_base;
        uint32_t active_size;
        uint32_t user_top;
        if ((user_stack_base == 0u) || (user_stack_bytes < 512u) ||
            ((user_stack_base & 0xFFu) != 0u) || ((user_stack_bytes & 0xFFu) != 0u)) {
            plasma_critical_exit(tok);
            return PLASMA_ERR_INVAL;
        }
        active_base = user_stack_base + PLASMA_MPU_GUARD_BYTES;
        active_size = user_stack_bytes - PLASMA_MPU_GUARD_BYTES;
        user_top = user_stack_base + user_stack_bytes;
        if (plasma_mpu_format_region(active_base, active_size,
                                     MS32_MPU_EN | MS32_MPU_R | MS32_MPU_W | MS32_MPU_USER,
                                     &slot->mpu_base3, &slot->mpu_limit3) != PLASMA_OK) {
            plasma_critical_exit(tok);
            return PLASMA_ERR_INVAL;
        }
        plasma_arch_init_task(slot, entry, arg, user_top, kernel_stack_top, flags);
    } else {
        plasma_arch_init_task(slot, entry, arg, 0u, kernel_stack_top, flags);
    }

    slot->state = PLASMA_TASK_READY;
    g_plasma_ready_bitmap |= (1u << priority);

    if (out_tcb != NULL) {
        *out_tcb = slot;
    }
    plasma_critical_exit(tok);
    return PLASMA_OK;
}

plasma_status_t plasma_task_configure_data_mpu(plasma_tcb_t *tcb, uint32_t data_base, uint32_t size_bytes) {
    if (tcb == NULL) {
        return PLASMA_ERR_INVAL;
    }
    return plasma_mpu_format_region(data_base, size_bytes,
                                    MS32_MPU_EN | MS32_MPU_R | MS32_MPU_W | MS32_MPU_USER,
                                    &tcb->mpu_base4, &tcb->mpu_limit4);
}

plasma_status_t plasma_task_set_priority(plasma_tcb_t *tcb, uint8_t new_priority) {
    uint32_t old_prio;
    uint32_t tok;
    if ((tcb == NULL) || (new_priority >= PLASMA_NUM_PRIORITIES)) {
        return PLASMA_ERR_INVAL;
    }
    tok = plasma_critical_enter();
    old_prio = tcb->priority;
    tcb->priority = (uint32_t)new_priority;
    plasma_sched_sync_prio_bit((uint8_t)old_prio);
    plasma_sched_sync_prio_bit(new_priority);
    plasma_critical_exit(tok);
    return PLASMA_OK;
}

plasma_status_t plasma_task_terminate(plasma_tcb_t *tcb) {
    uint32_t tok;
    if ((tcb == NULL) || (tcb->state == PLASMA_TASK_FREE)) {
        return PLASMA_ERR_INVAL;
    }
    tok = plasma_critical_enter();
    tcb->state = PLASMA_TASK_DEAD;
    plasma_sched_sync_prio_bit((uint8_t)tcb->priority);
    plasma_critical_exit(tok);
    return PLASMA_OK;
}

plasma_tcb_t *plasma_on_mpu_fault(uint32_t fault_addr, uint32_t mpu_cfg,
                                    uint32_t saved_frame_sp, plasma_fault_policy_t policy) {
    plasma_tcb_t *cur = g_plasma_current_tcb;
    if (cur == NULL) {
        return NULL;
    }

    cur->fault_count++;
    plasma_mpu_record_fault(cur->task_id, fault_addr, mpu_cfg);

    if (policy == PLASMA_FAULT_RESTART) {
        typedef void (*entry_fn_t)(void *);
        cur->kstack_sp = saved_frame_sp;
        plasma_arch_init_task(cur,
                              (entry_fn_t)(uintptr_t)cur->entry_addr,
                              NULL,
                              cur->usp_init,
                              cur->kstack_top,
                              cur->flags);
        cur->state = PLASMA_TASK_READY;
        g_plasma_ready_bitmap |= (1u << (cur->priority & 31u));
        return plasma_sched_switch(cur->kstack_sp);
    }

    cur->state = PLASMA_TASK_FAULTED;
    plasma_sched_sync_prio_bit((uint8_t)cur->priority);
    return plasma_sched_switch(saved_frame_sp);
}
