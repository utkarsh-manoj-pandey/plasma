/*
 * Plasma RTOS — 8-Region Hardware MPU Sandbox & Protection API
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_MPU_H
#define PLASMA_MPU_H

#include "plasma_types.h"

#define PLASMA_MPU_NUM_REGIONS      8u
#define PLASMA_MPU_GRANULARITY      256u
#define PLASMA_MPU_GUARD_BYTES      256u

/* Canonical Plasma RTOS Region Allocation (lowest index wins) */
#define PLASMA_MPU_REG_NULL_GUARD   0u  /* Static LOCK: 0x0000_0000..0xFF Kernel RO */
#define PLASMA_MPU_REG_SHARED_CODE  1u  /* Static LOCK: .text/.rodata USER R|X */
#define PLASMA_MPU_REG_KERN_MMIO    2u  /* Static LOCK: 0xF000_0000+ Kernel RW */
#define PLASMA_MPU_REG_TASK_STACK   3u  /* Dynamic    : Active Task User Stack R|W|USER */
#define PLASMA_MPU_REG_TASK_DATA    4u  /* Dynamic    : Active Task Private Data R|W|USER */
#define PLASMA_MPU_REG_TASK_IPC     5u  /* Dynamic    : Optional Shared IPC Grant */
#define PLASMA_MPU_REG_KERN_RAM     6u  /* Static LOCK: .data/.bss + Stack Guards Kernel RW */
#define PLASMA_MPU_REG_EXT_WINDOW   7u  /* Dynamic    : Optional SDRAM/Wishbone User Window */

typedef struct plasma_mpu_region {
    uint32_t base_addr;   /* Must be 256-byte aligned */
    uint32_t end_addr;    /* Inclusive byte end or page start (aligned down to 256B page) */
    uint32_t attrs;       /* MS32_MPU_EN | R | W | X | USER | CACHE | LOCK */
    bool     configured;
} plasma_mpu_region_t;

typedef struct plasma_mpu_fault_info {
    uint32_t total_faults;
    uint32_t last_fault_addr;
    uint32_t last_task_id;
    uint8_t  last_fault_kind;    /* 1=R, 2=W, 3=X */
    uint8_t  last_fault_region;  /* 0..7 or 0xF=default deny */
} plasma_mpu_fault_info_t;

plasma_status_t plasma_mpu_init_static(uint32_t code_start, uint32_t rodata_end,
                                       uint32_t kern_data_start, uint32_t kern_bss_end);
plasma_status_t plasma_mpu_format_region(uint32_t start_addr, uint32_t size_bytes, uint32_t attrs,
                                         uint32_t *out_base_reg, uint32_t *out_limit_reg);
plasma_status_t plasma_mpu_set_dynamic_region(uint8_t region_idx, uint32_t base_reg, uint32_t limit_reg);
void            plasma_mpu_apply_task_regions(uint32_t stack_base, uint32_t stack_limit,
                                              uint32_t data_base, uint32_t data_limit,
                                              bool allow_ipc, uint32_t ipc_base, uint32_t ipc_limit);
bool            plasma_mpu_check_access(uint32_t addr, bool is_priv, uint8_t kind_mask,
                                        uint8_t *out_region, bool kmpu_en, bool bg_kern_rwx);
void            plasma_mpu_record_fault(uint32_t task_id, uint32_t fault_addr, uint32_t mpu_cfg);
plasma_mpu_fault_info_t plasma_mpu_get_fault_info(void);

#endif /* PLASMA_MPU_H */
