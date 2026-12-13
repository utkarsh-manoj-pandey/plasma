/*
 * Plasma RTOS — Safety Watchdog Supervisor & Black-Box Crash Telemetry
 * Uses Nucleus SYSCTRL.RESET_SCRATCH (survives WDT/Soft resets) + WDT "WDT1".
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_HEALTH_H
#define PLASMA_HEALTH_H

#include "plasma_config.h"
#include "plasma_types.h"

#define PLASMA_BLACKBOX_MAGIC    0x50424231u /* "PBB1" */

typedef enum plasma_reset_reason {
    PLASMA_RST_POR       = 0u,
    PLASMA_RST_SOFT      = 1u,
    PLASMA_RST_WATCHDOG  = 2u
} plasma_reset_reason_t;

typedef struct plasma_blackbox_record {
    uint32_t magic;
    uint32_t reset_cause;
    uint32_t fault_task_id;
    uint32_t fault_ecause;
    uint32_t fault_epc;
    uint32_t fault_etval;
    uint32_t mpu_cfg;
    uint32_t missed_mask;
    uint32_t scratch_code;
} plasma_blackbox_record_t;

void            plasma_health_init(uint32_t wdt_timeout_ms, uint32_t wdt_window_ms, bool lock_wdt);
plasma_status_t plasma_health_register_task(uint32_t task_id, uint32_t max_missed_windows);
plasma_status_t plasma_health_checkin(uint32_t task_id);
bool            plasma_health_supervisor_poll(void);
void            plasma_health_record_panic(uint32_t task_id, uint32_t ecause,
                                           uint32_t epc, uint32_t etval, uint32_t mpu_cfg);
void            plasma_health_read_blackbox(plasma_blackbox_record_t *out_rec);
void            plasma_health_clear_reset_cause(void);

#endif /* PLASMA_HEALTH_H */
