/*
 * Plasma RTOS — 32-Bit Event Flag Synchronization Groups
 * SPDX-License-Identifier: Apache-2.0
 */
#include "plasma_event.h"

extern void plasma_sched_sync_prio_bit(uint8_t prio);

static bool event_matches(uint32_t flags, uint32_t wait_mask, uint32_t options) {
    if ((options & PLASMA_EVENT_WAIT_ALL) != 0u) {
        return (flags & wait_mask) == wait_mask;
    }
    return (flags & wait_mask) != 0u;
}

void plasma_event_init(plasma_event_group_t *eg) {
    uint32_t i;
    if (eg == NULL) {
        return;
    }
    plasma_spin_init(&eg->guard);
    eg->flags = 0u;
    for (i = 0u; i < PLASMA_MAX_TASKS; i++) {
        eg->waiters[i].waiting = false;
        eg->waiters[i].mask = 0u;
        eg->waiters[i].options = 0u;
        eg->waiters[i].matched_flags = 0u;
    }
}

plasma_status_t plasma_event_set(plasma_event_group_t *eg, uint32_t set_mask) {
    uint32_t i;
    uint32_t clear_accum = 0u;
    bool woke_any = false;

    if (eg == NULL) {
        return PLASMA_ERR_INVAL;
    }

    plasma_spin_lock(&eg->guard);
    eg->flags |= set_mask;

    for (i = 0u; i < PLASMA_MAX_TASKS; i++) {
        if (eg->waiters[i].waiting) {
            uint32_t wmask = eg->waiters[i].mask;
            uint32_t wopts = eg->waiters[i].options;
            if (event_matches(eg->flags, wmask, wopts)) {
                plasma_tcb_t *tcb = plasma_get_tcb_by_id(i);
                eg->waiters[i].matched_flags = eg->flags & wmask;
                eg->waiters[i].waiting = false;
                if ((wopts & PLASMA_EVENT_AUTO_CLEAR) != 0u) {
                    clear_accum |= wmask;
                }
                if ((tcb != NULL) && (tcb->state == PLASMA_TASK_BLOCKED)) {
                    tcb->state = PLASMA_TASK_READY;
                    plasma_sched_sync_prio_bit((uint8_t)tcb->priority);
                    woke_any = true;
                }
            }
        }
    }

    eg->flags &= ~clear_accum;
    plasma_spin_unlock(&eg->guard);
    if (woke_any) {
        plasma_yield();
    }
    return PLASMA_OK;
}

plasma_status_t plasma_event_clear(plasma_event_group_t *eg, uint32_t clear_mask) {
    if (eg == NULL) {
        return PLASMA_ERR_INVAL;
    }
    plasma_spin_lock(&eg->guard);
    eg->flags &= ~clear_mask;
    plasma_spin_unlock(&eg->guard);
    return PLASMA_OK;
}

plasma_status_t plasma_event_wait(plasma_event_group_t *eg, uint32_t wait_mask,
                                  uint32_t options, uint32_t *out_flags) {
    plasma_tcb_t *cur;
    if ((eg == NULL) || (wait_mask == 0u)) {
        return PLASMA_ERR_INVAL;
    }

    plasma_spin_lock(&eg->guard);
    if (event_matches(eg->flags, wait_mask, options)) {
        if (out_flags != NULL) {
            *out_flags = eg->flags & wait_mask;
        }
        if ((options & PLASMA_EVENT_AUTO_CLEAR) != 0u) {
            eg->flags &= ~wait_mask;
        }
        plasma_spin_unlock(&eg->guard);
        return PLASMA_OK;
    }

    cur = plasma_get_current_tcb();
    if ((cur != NULL) && (cur->task_id < PLASMA_MAX_TASKS)) {
        eg->waiters[cur->task_id].waiting = true;
        eg->waiters[cur->task_id].mask = wait_mask;
        eg->waiters[cur->task_id].options = options;
        eg->waiters[cur->task_id].matched_flags = 0u;
        cur->state = PLASMA_TASK_BLOCKED;
        plasma_sched_sync_prio_bit((uint8_t)cur->priority);
        plasma_yield();
    }
    plasma_spin_unlock(&eg->guard);
    return PLASMA_ERR_BUSY;
}

uint32_t plasma_event_get(const plasma_event_group_t *eg) {
    return (eg != NULL) ? eg->flags : 0u;
}
