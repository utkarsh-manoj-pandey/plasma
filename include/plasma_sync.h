/*
 * Plasma RTOS — Synchronization Primitives & Lock-Free/Thread-Safe IPC
 * Covers: Spinlocks (AMOSWAP), Priority-Inheritance Mutex (LR.W/SC.W),
 *         Counting Semaphores, and Bounded Ring Message Queues.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_SYNC_H
#define PLASMA_SYNC_H

#include "plasma_config.h"
#include "plasma_types.h"
#include "plasma_kernel.h"

typedef struct plasma_spinlock {
    volatile uint32_t locked;
} plasma_spinlock_t;

typedef struct plasma_mutex {
    volatile uint32_t lock_word;
    plasma_tcb_t     *owner;
    uint32_t          owner_orig_prio;
    uint32_t          waiters_bitmap;
    bool              priority_inherited;
} plasma_mutex_t;

typedef struct plasma_sem {
    plasma_spinlock_t guard;
    uint32_t          count;
    uint32_t          max_count;
    uint32_t          waiters_bitmap;
} plasma_sem_t;

#define PLASMA_QUEUE_CAP 16u

typedef struct plasma_msg_queue {
    plasma_spinlock_t guard;
    uint32_t          head;
    uint32_t          tail;
    uint32_t          count;
    uint32_t          capacity;
    uint32_t          buffer[PLASMA_QUEUE_CAP];
} plasma_msg_queue_t;

/* Atomic Spinlocks */
void            plasma_spin_init(plasma_spinlock_t *lk);
void            plasma_spin_lock(plasma_spinlock_t *lk);
bool            plasma_spin_trylock(plasma_spinlock_t *lk);
void            plasma_spin_unlock(plasma_spinlock_t *lk);

/* Priority-Inheritance Mutex */
void            plasma_mutex_init(plasma_mutex_t *mtx);
plasma_status_t plasma_mutex_trylock(plasma_mutex_t *mtx);
plasma_status_t plasma_mutex_lock(plasma_mutex_t *mtx);
plasma_status_t plasma_mutex_unlock(plasma_mutex_t *mtx);

/* Counting / Binary Semaphore */
plasma_status_t plasma_sem_init(plasma_sem_t *sem, uint32_t initial_count, uint32_t max_count);
plasma_status_t plasma_sem_trywait(plasma_sem_t *sem);
plasma_status_t plasma_sem_post(plasma_sem_t *sem);

/* Thread-Safe Bounded Ring Queue */
plasma_status_t plasma_queue_init(plasma_msg_queue_t *q, uint32_t capacity);
plasma_status_t plasma_queue_send(plasma_msg_queue_t *q, uint32_t word);
plasma_status_t plasma_queue_recv(plasma_msg_queue_t *q, uint32_t *out_word);
uint32_t        plasma_queue_count(const plasma_msg_queue_t *q);

#endif /* PLASMA_SYNC_H */
