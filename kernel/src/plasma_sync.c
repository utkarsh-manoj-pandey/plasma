/*
 * Plasma RTOS — Synchronization Primitives Implementation
 * Implements AMOSWAP spinlocks, Priority-Inheritance LR/SC mutexes, semaphores,
 * and thread-safe bounded ring queues.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "../../include/plasma_sync.h"
#include "../../include/plasma_arch.h"

extern void plasma_sched_sync_prio_bit(uint8_t prio);
extern plasma_tcb_t *plasma_get_tcb_by_id(uint32_t task_id);

void plasma_spin_init(plasma_spinlock_t *lk) {
    if (lk != NULL) {
        lk->locked = 0u;
    }
}

void plasma_spin_lock(plasma_spinlock_t *lk) {
    if (lk == NULL) {
        return;
    }
    while (plasma_arch_amo_swap(&lk->locked, 1u) != 0u) {
        while (lk->locked != 0u) {
        }
    }
}

bool plasma_spin_trylock(plasma_spinlock_t *lk) {
    if (lk == NULL) {
        return false;
    }
    return plasma_arch_amo_swap(&lk->locked, 1u) == 0u;
}

void plasma_spin_unlock(plasma_spinlock_t *lk) {
    if (lk != NULL) {
        (void)plasma_arch_amo_swap(&lk->locked, 0u);
    }
}

void plasma_mutex_init(plasma_mutex_t *mtx) {
    if (mtx == NULL) {
        return;
    }
    mtx->lock_word = 0u;
    mtx->owner = NULL;
    mtx->owner_orig_prio = 0u;
    mtx->waiters_bitmap = 0u;
    mtx->priority_inherited = false;
}

plasma_status_t plasma_mutex_trylock(plasma_mutex_t *mtx) {
    uint32_t cur_val;
    plasma_tcb_t *cur;
    uint32_t tok;

    if (mtx == NULL) {
        return PLASMA_ERR_INVAL;
    }

    tok = plasma_critical_enter();
    cur = plasma_get_current_tcb();
    cur_val = plasma_arch_lr_w(&mtx->lock_word);
    if (cur_val == 0u) {
        uint32_t tag = (cur != NULL) ? (cur->task_id + 1u) : 1u;
        if (plasma_arch_sc_w(&mtx->lock_word, tag) == 0u) {
            mtx->owner = cur;
            mtx->owner_orig_prio = (cur != NULL) ? cur->priority : 0u;
            mtx->priority_inherited = false;
            plasma_critical_exit(tok);
            return PLASMA_OK;
        }
    }
    plasma_critical_exit(tok);
    return PLASMA_ERR_BUSY;
}

plasma_status_t plasma_mutex_lock(plasma_mutex_t *mtx) {
    uint32_t tok;
    plasma_tcb_t *cur;

    if (mtx == NULL) {
        return PLASMA_ERR_INVAL;
    }

    if (plasma_mutex_trylock(mtx) == PLASMA_OK) {
        return PLASMA_OK;
    }

    tok = plasma_critical_enter();
    cur = plasma_get_current_tcb();
    if ((cur != NULL) && (mtx->owner == cur)) {
        plasma_critical_exit(tok);
        return PLASMA_ERR_STATE; /* Non-recursive mutex deadlock guard */
    }
    if ((cur != NULL) && (mtx->owner != NULL)) {
        mtx->waiters_bitmap |= (1u << (cur->task_id & 31u));
#if PLASMA_ENABLE_PI_MUTEX
        if (cur->priority > mtx->owner->priority) {
            (void)plasma_task_set_priority(mtx->owner, (uint8_t)cur->priority);
            mtx->priority_inherited = true;
        }
#endif
        cur->state = PLASMA_TASK_BLOCKED;
        plasma_sched_sync_prio_bit((uint8_t)cur->priority);
        plasma_yield();
    }
    plasma_critical_exit(tok);
    return PLASMA_ERR_BUSY;
}

plasma_status_t plasma_mutex_unlock(plasma_mutex_t *mtx) {
    uint32_t tok;
    plasma_tcb_t *cur;
    plasma_tcb_t *best_waiter = NULL;
    uint32_t best_prio = 0u;
    uint32_t id;

    if (mtx == NULL) {
        return PLASMA_ERR_INVAL;
    }

    tok = plasma_critical_enter();
    cur = plasma_get_current_tcb();
    if ((mtx->owner != NULL) && (cur != NULL) && (mtx->owner != cur)) {
        plasma_critical_exit(tok);
        return PLASMA_ERR_NOT_OWN;
    }

#if PLASMA_ENABLE_PI_MUTEX
    if (mtx->priority_inherited && (mtx->owner != NULL)) {
        (void)plasma_task_set_priority(mtx->owner, (uint8_t)mtx->owner_orig_prio);
        mtx->priority_inherited = false;
    }
#endif

    /* Wake highest-priority waiting task if any */
    for (id = 0u; id < PLASMA_MAX_TASKS; id++) {
        if ((mtx->waiters_bitmap & (1u << id)) != 0u) {
            plasma_tcb_t *cand = plasma_get_tcb_by_id(id);
            if ((cand != NULL) && ((best_waiter == NULL) || (cand->priority > best_prio))) {
                best_waiter = cand;
                best_prio = cand->priority;
            }
        }
    }

    if (best_waiter != NULL) {
        mtx->waiters_bitmap &= ~(1u << best_waiter->task_id);
        mtx->owner = best_waiter;
        mtx->owner_orig_prio = best_waiter->priority;
        mtx->lock_word = best_waiter->task_id + 1u;
        best_waiter->state = PLASMA_TASK_READY;
        plasma_sched_sync_prio_bit((uint8_t)best_waiter->priority);
        plasma_yield();
    } else {
        mtx->owner = NULL;
        (void)plasma_arch_amo_swap(&mtx->lock_word, 0u);
    }

    plasma_critical_exit(tok);
    return PLASMA_OK;
}

plasma_status_t plasma_sem_init(plasma_sem_t *sem, uint32_t initial_count, uint32_t max_count) {
    if ((sem == NULL) || (max_count == 0u) || (initial_count > max_count)) {
        return PLASMA_ERR_INVAL;
    }
    plasma_spin_init(&sem->guard);
    sem->count = initial_count;
    sem->max_count = max_count;
    sem->waiters_bitmap = 0u;
    return PLASMA_OK;
}

plasma_status_t plasma_sem_trywait(plasma_sem_t *sem) {
    plasma_status_t st = PLASMA_ERR_BUSY;
    if (sem == NULL) {
        return PLASMA_ERR_INVAL;
    }
    plasma_spin_lock(&sem->guard);
    if (sem->count > 0u) {
        sem->count--;
        st = PLASMA_OK;
    }
    plasma_spin_unlock(&sem->guard);
    return st;
}

plasma_status_t plasma_sem_post(plasma_sem_t *sem) {
    plasma_status_t st = PLASMA_ERR_FULL;
    if (sem == NULL) {
        return PLASMA_ERR_INVAL;
    }
    plasma_spin_lock(&sem->guard);
    if (sem->count < sem->max_count) {
        sem->count++;
        st = PLASMA_OK;
    }
    plasma_spin_unlock(&sem->guard);
    return st;
}

plasma_status_t plasma_queue_init(plasma_msg_queue_t *q, uint32_t capacity) {
    uint32_t i;
    if ((q == NULL) || (capacity == 0u) || (capacity > PLASMA_QUEUE_CAP)) {
        return PLASMA_ERR_INVAL;
    }
    plasma_spin_init(&q->guard);
    q->head = 0u;
    q->tail = 0u;
    q->count = 0u;
    q->capacity = capacity;
    for (i = 0u; i < PLASMA_QUEUE_CAP; i++) {
        q->buffer[i] = 0u;
    }
    return PLASMA_OK;
}

plasma_status_t plasma_queue_send(plasma_msg_queue_t *q, uint32_t word) {
    plasma_status_t st = PLASMA_ERR_FULL;
    if (q == NULL) {
        return PLASMA_ERR_INVAL;
    }
    plasma_spin_lock(&q->guard);
    if (q->count < q->capacity) {
        q->buffer[q->head] = word;
        q->head = (q->head + 1u) % q->capacity;
        q->count++;
        st = PLASMA_OK;
    }
    plasma_spin_unlock(&q->guard);
    return st;
}

plasma_status_t plasma_queue_recv(plasma_msg_queue_t *q, uint32_t *out_word) {
    plasma_status_t st = PLASMA_ERR_EMPTY;
    if ((q == NULL) || (out_word == NULL)) {
        return PLASMA_ERR_INVAL;
    }
    plasma_spin_lock(&q->guard);
    if (q->count > 0u) {
        *out_word = q->buffer[q->tail];
        q->tail = (q->tail + 1u) % q->capacity;
        q->count--;
        st = PLASMA_OK;
    }
    plasma_spin_unlock(&q->guard);
    return st;
}

uint32_t plasma_queue_count(const plasma_msg_queue_t *q) {
    return (q != NULL) ? q->count : 0u;
}
