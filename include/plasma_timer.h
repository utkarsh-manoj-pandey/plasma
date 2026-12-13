/*
 * Plasma RTOS — Software Timer Daemon & Deadline Manager API
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_TIMER_H
#define PLASMA_TIMER_H

#include "plasma_config.h"
#include "plasma_types.h"

typedef void (*plasma_timer_cb_t)(void *user_arg);

typedef enum plasma_timer_mode {
    PLASMA_TIMER_ONESHOT  = 0u,
    PLASMA_TIMER_PERIODIC = 1u
} plasma_timer_mode_t;

typedef struct plasma_sw_timer {
    bool                allocated;
    bool                active;
    plasma_timer_mode_t mode;
    uint32_t            timer_id;
    uint32_t            period_ticks;
    uint64_t            expire_tick;
    uint32_t            fire_count;
    uint32_t            overrun_count;
    plasma_timer_cb_t   callback;
    void               *user_arg;
    char                name[16];
} plasma_sw_timer_t;

void            plasma_timer_subsystem_init(void);
plasma_status_t plasma_timer_create(plasma_sw_timer_t **out_timer,
                                    const char *name,
                                    uint32_t period_ticks,
                                    plasma_timer_mode_t mode,
                                    plasma_timer_cb_t callback,
                                    void *user_arg);
plasma_status_t plasma_timer_start(plasma_sw_timer_t *tmr);
plasma_status_t plasma_timer_stop(plasma_sw_timer_t *tmr);
plasma_status_t plasma_timer_change_period(plasma_sw_timer_t *tmr, uint32_t new_period_ticks);
plasma_status_t plasma_timer_delete(plasma_sw_timer_t *tmr);
uint32_t        plasma_timer_process_tick(uint64_t current_tick);
uint64_t        plasma_timer_earliest_deadline(uint64_t now_tick);
uint32_t        plasma_timer_active_count(void);

#endif /* PLASMA_TIMER_H */
