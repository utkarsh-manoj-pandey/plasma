/*
 * Plasma RTOS — Core Types, Error Codes & ABI Safety Assertions
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_TYPES_H
#define PLASMA_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum plasma_status {
    PLASMA_OK           = 0,
    PLASMA_ERR_INVAL    = -1,
    PLASMA_ERR_NOMEM    = -2,
    PLASMA_ERR_BUSY     = -3,
    PLASMA_ERR_PERM     = -4,
    PLASMA_ERR_TIMEOUT  = -5,
    PLASMA_ERR_FULL     = -6,
    PLASMA_ERR_EMPTY    = -7,
    PLASMA_ERR_NOT_OWN  = -8,
    PLASMA_ERR_CRC      = -9,
    PLASMA_ERR_STATE    = -10,
    PLASMA_ERR_IO       = -11
} plasma_status_t;

typedef enum plasma_task_state {
    PLASMA_TASK_FREE     = 0u,
    PLASMA_TASK_READY    = 1u,
    PLASMA_TASK_RUNNING  = 2u,
    PLASMA_TASK_SLEEPING = 3u,
    PLASMA_TASK_BLOCKED  = 4u,
    PLASMA_TASK_FAULTED  = 5u,
    PLASMA_TASK_DEAD     = 6u
} plasma_task_state_t;

typedef enum plasma_fault_policy {
    PLASMA_FAULT_QUARANTINE = 0u,
    PLASMA_FAULT_RESTART    = 1u,
    PLASMA_FAULT_PANIC      = 2u
} plasma_fault_policy_t;

#define PLASMA_TASK_FLAG_KERNEL     (1u << 0)
#define PLASMA_TASK_FLAG_ALLOW_IPC  (1u << 1)
#define PLASMA_TASK_FLAG_AUTONOMOUS (1u << 2)

#define PLASMA_STATIC_ASSERT(cond, name) \
    typedef char plasma_static_assert_##name[(cond) ? 1 : -1]

#endif /* PLASMA_TYPES_H */
