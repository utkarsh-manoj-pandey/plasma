/*
 * Plasma RTOS — Safety Watchdog Supervisor & Black-Box Crash Telemetry
 * SPDX-License-Identifier: Apache-2.0
 */
#include "plasma_health.h"
#include "plasma_drivers.h"
#include "plasma_arch.h"

typedef struct task_health_slot {
    bool     monitored;
    bool     checked_in;
    uint32_t max_missed;
    uint32_t missed_count;
} task_health_slot_t;

static task_health_slot_t       g_health_slots[PLASMA_MAX_TASKS];
static plasma_blackbox_record_t g_blackbox_ram;
static bool                     g_wdt_enabled = false;

void plasma_health_init(uint32_t wdt_timeout_ms, uint32_t wdt_window_ms, bool lock_wdt) {
    uint32_t i;
    uint32_t scratch = plasma_arch_mmio_read32(NUCLEUS_SYSCTRL_BASE + 0x18u);
    uint32_t rst_cause = plasma_arch_mmio_read32(NUCLEUS_SYSCTRL_BASE + 0x08u) & 0x3u;

    for (i = 0u; i < PLASMA_MAX_TASKS; i++) {
        g_health_slots[i].monitored = false;
        g_health_slots[i].checked_in = false;
        g_health_slots[i].max_missed = 0u;
        g_health_slots[i].missed_count = 0u;
    }

    /* Recover any pre-reset telemetry persisted across WDT/Soft resets */
    g_blackbox_ram.reset_cause = rst_cause;
    g_blackbox_ram.scratch_code = scratch;
    if ((scratch & 0xFFFF0000u) == 0xB0000000u) {
        g_blackbox_ram.magic = PLASMA_BLACKBOX_MAGIC;
        g_blackbox_ram.fault_task_id = (scratch >> 8) & 0xFFu;
        g_blackbox_ram.fault_ecause = scratch & 0xFFu;
    }

    if (wdt_timeout_ms > 0u) {
        plasma_wdt_start(wdt_timeout_ms, wdt_window_ms, lock_wdt);
        g_wdt_enabled = true;
    } else {
        g_wdt_enabled = false;
    }
}

plasma_status_t plasma_health_register_task(uint32_t task_id, uint32_t max_missed_windows) {
    if (task_id >= PLASMA_MAX_TASKS) {
        return PLASMA_ERR_INVAL;
    }
    g_health_slots[task_id].monitored = true;
    g_health_slots[task_id].checked_in = false;
    g_health_slots[task_id].max_missed = max_missed_windows;
    g_health_slots[task_id].missed_count = 0u;
    return PLASMA_OK;
}

plasma_status_t plasma_health_checkin(uint32_t task_id) {
    if ((task_id >= PLASMA_MAX_TASKS) || (!g_health_slots[task_id].monitored)) {
        return PLASMA_ERR_INVAL;
    }
    g_health_slots[task_id].checked_in = true;
    g_health_slots[task_id].missed_count = 0u;
    return PLASMA_OK;
}

bool plasma_health_supervisor_poll(void) {
    uint32_t i;
    bool all_healthy = true;
    uint32_t missed_mask = 0u;

    for (i = 0u; i < PLASMA_MAX_TASKS; i++) {
        if (!g_health_slots[i].monitored) {
            continue;
        }
        if (g_health_slots[i].checked_in) {
            g_health_slots[i].checked_in = false;
            g_health_slots[i].missed_count = 0u;
        } else {
            g_health_slots[i].missed_count++;
            if (g_health_slots[i].missed_count > g_health_slots[i].max_missed) {
                all_healthy = false;
                missed_mask |= (1u << i);
            }
        }
    }

    if (all_healthy) {
        if (g_wdt_enabled) {
            plasma_wdt_feed();
        }
        return true;
    }

    /* Persist faulted task mask into warm-reset-surviving SYSCTRL.RESET_SCRATCH */
    g_blackbox_ram.magic = PLASMA_BLACKBOX_MAGIC;
    g_blackbox_ram.missed_mask = missed_mask;
    plasma_arch_mmio_write32(NUCLEUS_SYSCTRL_BASE + 0x18u, 0xB00000FFu | ((missed_mask & 0xFFu) << 8));
    return false;
}

void plasma_health_record_panic(uint32_t task_id, uint32_t ecause,
                                uint32_t epc, uint32_t etval, uint32_t mpu_cfg) {
    uint32_t scratch_tag = 0xB0000000u | ((task_id & 0xFFu) << 8) | (ecause & 0xFFu);
    g_blackbox_ram.magic = PLASMA_BLACKBOX_MAGIC;
    g_blackbox_ram.fault_task_id = task_id;
    g_blackbox_ram.fault_ecause = ecause;
    g_blackbox_ram.fault_epc = epc;
    g_blackbox_ram.fault_etval = etval;
    g_blackbox_ram.mpu_cfg = mpu_cfg;
    g_blackbox_ram.scratch_code = scratch_tag;
    plasma_arch_mmio_write32(NUCLEUS_SYSCTRL_BASE + 0x18u, scratch_tag);
}

void plasma_health_read_blackbox(plasma_blackbox_record_t *out_rec) {
    if (out_rec != NULL) {
        *out_rec = g_blackbox_ram;
    }
}

void plasma_health_clear_reset_cause(void) {
    plasma_arch_mmio_write32(NUCLEUS_SYSCTRL_BASE + 0x08u, 1u);
    plasma_arch_mmio_write32(NUCLEUS_SYSCTRL_BASE + 0x18u, 0u);
}
