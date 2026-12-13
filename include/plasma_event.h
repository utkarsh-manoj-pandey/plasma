/*
 * Plasma RTOS — 32-Bit Event Flag Synchronization Groups
 * Supports Wait-Any (OR), Wait-All (AND), Auto-Clear, and Multi-Task Wakeup.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_EVENT_H
#define PLASMA_EVENT_H

#include "plasma_config.h"
#include "plasma_types.h"
#include "plasma_sync.h"

#define PLASMA_EVENT_WAIT_ANY   0x00u
#define PLASMA_EVENT_WAIT_ALL   0x01u
#define PLASMA_EVENT_AUTO_CLEAR 0x02u

typedef struct plasma_event_waiter {
    bool     waiting;
    uint32_t mask;
    uint32_t options;
    uint32_t matched_flags;
} plasma_event_waiter_t;

typedef struct plasma_event_group {
    plasma_spinlock_t     guard;
    uint32_t              flags;
    plasma_event_waiter_t waiters[PLASMA_MAX_TASKS];
} plasma_event_group_t;

void            plasma_event_init(plasma_event_group_t *eg);
plasma_status_t plasma_event_set(plasma_event_group_t *eg, uint32_t set_mask);
plasma_status_t plasma_event_clear(plasma_event_group_t *eg, uint32_t clear_mask);
plasma_status_t plasma_event_wait(plasma_event_group_t *eg, uint32_t wait_mask,
                                  uint32_t options, uint32_t *out_flags);
uint32_t        plasma_event_get(const plasma_event_group_t *eg);

#endif /* PLASMA_EVENT_H */
