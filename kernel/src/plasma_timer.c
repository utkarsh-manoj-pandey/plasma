/*
 * Plasma RTOS — Software Timer Daemon & Deadline Manager
 * SPDX-License-Identifier: Apache-2.0
 */
#include "plasma_timer.h"
#include "plasma_kernel.h"

static plasma_sw_timer_t g_timers[PLASMA_MAX_TIMERS];

static void copy_name16(char *dst, const char *src) {
    uint32_t i;
    for (i = 0u; i < 15u; i++) {
        if ((src == NULL) || (src[i] == '\0')) {
            break;
        }
        dst[i] = src[i];
    }
    dst[i] = '\0';
}

void plasma_timer_subsystem_init(void) {
    uint32_t i;
    for (i = 0u; i < PLASMA_MAX_TIMERS; i++) {
        g_timers[i].allocated = false;
        g_timers[i].active = false;
        g_timers[i].mode = PLASMA_TIMER_ONESHOT;
        g_timers[i].timer_id = i;
        g_timers[i].period_ticks = 0u;
        g_timers[i].expire_tick = 0ULL;
        g_timers[i].fire_count = 0u;
        g_timers[i].overrun_count = 0u;
        g_timers[i].callback = NULL;
        g_timers[i].user_arg = NULL;
        g_timers[i].name[0] = '\0';
    }
}

plasma_status_t plasma_timer_create(plasma_sw_timer_t **out_timer,
                                    const char *name,
                                    uint32_t period_ticks,
                                    plasma_timer_mode_t mode,
                                    plasma_timer_cb_t callback,
                                    void *user_arg) {
    uint32_t i;
    uint32_t tok;
    if ((out_timer == NULL) || (period_ticks == 0u) || (callback == NULL)) {
        return PLASMA_ERR_INVAL;
    }

    tok = plasma_critical_enter();
    for (i = 0u; i < PLASMA_MAX_TIMERS; i++) {
        if (!g_timers[i].allocated) {
            g_timers[i].allocated = true;
            g_timers[i].active = false;
            g_timers[i].mode = mode;
            g_timers[i].timer_id = i;
            g_timers[i].period_ticks = period_ticks;
            g_timers[i].expire_tick = 0ULL;
            g_timers[i].fire_count = 0u;
            g_timers[i].overrun_count = 0u;
            g_timers[i].callback = callback;
            g_timers[i].user_arg = user_arg;
            copy_name16(g_timers[i].name, name);
            *out_timer = &g_timers[i];
            plasma_critical_exit(tok);
            return PLASMA_OK;
        }
    }
    plasma_critical_exit(tok);
    return PLASMA_ERR_NOMEM;
}

plasma_status_t plasma_timer_start(plasma_sw_timer_t *tmr) {
    uint32_t tok;
    if ((tmr == NULL) || (!tmr->allocated) || (tmr->period_ticks == 0u)) {
        return PLASMA_ERR_INVAL;
    }
    tok = plasma_critical_enter();
    tmr->expire_tick = plasma_get_ticks() + (uint64_t)tmr->period_ticks;
    tmr->active = true;
    plasma_critical_exit(tok);
    return PLASMA_OK;
}

plasma_status_t plasma_timer_stop(plasma_sw_timer_t *tmr) {
    uint32_t tok;
    if ((tmr == NULL) || (!tmr->allocated)) {
        return PLASMA_ERR_INVAL;
    }
    tok = plasma_critical_enter();
    tmr->active = false;
    plasma_critical_exit(tok);
    return PLASMA_OK;
}

plasma_status_t plasma_timer_change_period(plasma_sw_timer_t *tmr, uint32_t new_period_ticks) {
    uint32_t tok;
    if ((tmr == NULL) || (!tmr->allocated) || (new_period_ticks == 0u)) {
        return PLASMA_ERR_INVAL;
    }
    tok = plasma_critical_enter();
    tmr->period_ticks = new_period_ticks;
    if (tmr->active) {
        tmr->expire_tick = plasma_get_ticks() + (uint64_t)new_period_ticks;
    }
    plasma_critical_exit(tok);
    return PLASMA_OK;
}

plasma_status_t plasma_timer_delete(plasma_sw_timer_t *tmr) {
    uint32_t tok;
    if ((tmr == NULL) || (!tmr->allocated)) {
        return PLASMA_ERR_INVAL;
    }
    tok = plasma_critical_enter();
    tmr->active = false;
    tmr->allocated = false;
    tmr->callback = NULL;
    plasma_critical_exit(tok);
    return PLASMA_OK;
}

uint32_t plasma_timer_process_tick(uint64_t current_tick) {
    uint32_t i;
    uint32_t fired = 0u;
    for (i = 0u; i < PLASMA_MAX_TIMERS; i++) {
        if (g_timers[i].allocated && g_timers[i].active && (current_tick >= g_timers[i].expire_tick)) {
            plasma_timer_cb_t cb = g_timers[i].callback;
            void *arg = g_timers[i].user_arg;
            if (current_tick > g_timers[i].expire_tick) {
                g_timers[i].overrun_count++;
            }
            g_timers[i].fire_count++;
            if (g_timers[i].mode == PLASMA_TIMER_PERIODIC) {
                g_timers[i].expire_tick = current_tick + (uint64_t)g_timers[i].period_ticks;
            } else {
                g_timers[i].active = false;
            }
            fired++;
            if (cb != NULL) {
                cb(arg);
            }
        }
    }
    return fired;
}

uint64_t plasma_timer_earliest_deadline(uint64_t now_tick) {
    uint64_t earliest = 0xFFFFFFFFFFFFFFFFULL;
    uint32_t i;
    (void)now_tick;
    for (i = 0u; i < PLASMA_MAX_TIMERS; i++) {
        if (g_timers[i].allocated && g_timers[i].active && (g_timers[i].expire_tick < earliest)) {
            earliest = g_timers[i].expire_tick;
        }
    }
    return earliest;
}

uint32_t plasma_timer_active_count(void) {
    uint32_t i;
    uint32_t cnt = 0u;
    for (i = 0u; i < PLASMA_MAX_TIMERS; i++) {
        if (g_timers[i].allocated && g_timers[i].active) {
            cnt++;
        }
    }
    return cnt;
}
