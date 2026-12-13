/*
 * Plasma RTOS — 8-Region Hardware MPU Manager & Reference Software Matcher
 * Mirrors Nucleus ms32_mpu.sv lowest-index priority & irreversible LOCK bits.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "../../include/plasma_mpu.h"
#include "../../include/plasma_arch.h"

static plasma_mpu_fault_info_t g_mpu_fault_info;

static uint32_t align_up_256(uint32_t val) {
    return (val + 255u) & ~0xFFu;
}

plasma_status_t plasma_mpu_format_region(uint32_t start_addr, uint32_t size_bytes, uint32_t attrs,
                                         uint32_t *out_base_reg, uint32_t *out_limit_reg) {
    uint32_t end_addr;
    uint32_t last_page;
    if ((out_base_reg == NULL) || (out_limit_reg == NULL) || (size_bytes == 0u)) {
        return PLASMA_ERR_INVAL;
    }
    if (((start_addr & 0xFFu) != 0u) || ((size_bytes & 0xFFu) != 0u)) {
        return PLASMA_ERR_INVAL;
    }
    end_addr = start_addr + size_bytes;
    if (end_addr < start_addr) {
        return PLASMA_ERR_INVAL;
    }
    last_page = end_addr - 256u;
    *out_base_reg  = (start_addr & 0xFFFFFF00u) | (attrs & 0xFFu);
    *out_limit_reg = (last_page & 0xFFFFFF00u);
    return PLASMA_OK;
}

plasma_status_t plasma_mpu_init_static(uint32_t code_start, uint32_t rodata_end,
                                       uint32_t kern_data_start, uint32_t kern_bss_end) {
    uint32_t code_b, code_l, kram_b, kram_l;
    uint32_t code_end_al, kram_end_al;
    uint8_t idx;

    g_mpu_fault_info.total_faults = 0u;
    g_mpu_fault_info.last_fault_addr = 0u;
    g_mpu_fault_info.last_task_id = 0u;
    g_mpu_fault_info.last_fault_kind = 0u;
    g_mpu_fault_info.last_fault_region = 0u;

    /* Region 0: 0x0000_0000 .. 0x0000_00FF Null Pointer & Vector Guard (LOCK, Kernel RO) */
    plasma_arch_mpu_write_region(PLASMA_MPU_REG_NULL_GUARD,
                                 MS32_MPU_MAKE_BASE(0x00000000u, MS32_MPU_EN | MS32_MPU_R | MS32_MPU_LOCK),
                                 MS32_MPU_MAKE_LIMIT(0x00000000u));

    /* Region 1: Shared User+Kernel Executable Code & Rodata (LOCK, USER R|X) */
    code_start &= ~0xFFu;
    code_end_al = align_up_256((rodata_end > code_start) ? rodata_end : (code_start + 256u));
    code_b = MS32_MPU_MAKE_BASE(code_start, MS32_MPU_EN | MS32_MPU_R | MS32_MPU_X | MS32_MPU_USER | MS32_MPU_LOCK);
    code_l = MS32_MPU_MAKE_LIMIT(code_end_al - 256u);
    plasma_arch_mpu_write_region(PLASMA_MPU_REG_SHARED_CODE, code_b, code_l);

    /* Region 2: Privileged SoC MMIO 0xF000_0000 .. 0xFFFF_FFFF (LOCK, Kernel RW only) */
    plasma_arch_mpu_write_region(PLASMA_MPU_REG_KERN_MMIO,
                                 MS32_MPU_MAKE_BASE(0xF0000000u, MS32_MPU_EN | MS32_MPU_R | MS32_MPU_W | MS32_MPU_LOCK),
                                 MS32_MPU_MAKE_LIMIT(0xFFFFFF00u));

    /* Region 6: Kernel Private RAM + Guard Pages (LOCK, Kernel RW only) */
    kern_data_start &= ~0xFFu;
    kram_end_al = align_up_256((kern_bss_end > kern_data_start) ? kern_bss_end : (kern_data_start + 256u));
    kram_b = MS32_MPU_MAKE_BASE(kern_data_start, MS32_MPU_EN | MS32_MPU_R | MS32_MPU_W | MS32_MPU_LOCK);
    kram_l = MS32_MPU_MAKE_LIMIT(kram_end_al - 256u);
    plasma_arch_mpu_write_region(PLASMA_MPU_REG_KERN_RAM, kram_b, kram_l);

    /* Clear dynamic slots 3, 4, 5, 7 */
    for (idx = 3u; idx <= 7u; idx++) {
        if (idx != PLASMA_MPU_REG_KERN_RAM) {
            plasma_arch_mpu_write_region(idx, 0u, 0u);
        }
    }

    plasma_arch_mpu_inv();
    return PLASMA_OK;
}

plasma_status_t plasma_mpu_set_dynamic_region(uint8_t region_idx, uint32_t base_reg, uint32_t limit_reg) {
    if ((region_idx == PLASMA_MPU_REG_NULL_GUARD) ||
        (region_idx == PLASMA_MPU_REG_SHARED_CODE) ||
        (region_idx == PLASMA_MPU_REG_KERN_MMIO) ||
        (region_idx == PLASMA_MPU_REG_KERN_RAM) ||
        (region_idx >= PLASMA_MPU_NUM_REGIONS)) {
        return PLASMA_ERR_PERM;
    }
    plasma_arch_mpu_write_region(region_idx, base_reg, limit_reg);
    plasma_arch_mpu_inv();
    return PLASMA_OK;
}

void plasma_mpu_apply_task_regions(uint32_t stack_base, uint32_t stack_limit,
                                   uint32_t data_base, uint32_t data_limit,
                                   bool allow_ipc, uint32_t ipc_base, uint32_t ipc_limit) {
    plasma_arch_mpu_write_region(PLASMA_MPU_REG_TASK_STACK, stack_base, stack_limit);
    plasma_arch_mpu_write_region(PLASMA_MPU_REG_TASK_DATA, data_base, data_limit);
    if (allow_ipc) {
        plasma_arch_mpu_write_region(PLASMA_MPU_REG_TASK_IPC, ipc_base, ipc_limit);
    } else {
        plasma_arch_mpu_write_region(PLASMA_MPU_REG_TASK_IPC, 0u, 0u);
    }
    plasma_arch_mpu_inv();
}

bool plasma_mpu_check_access(uint32_t addr, bool is_priv, uint8_t kind_mask,
                             uint8_t *out_region, bool kmpu_en, bool bg_kern_rwx) {
    uint32_t page = addr >> 8;
    uint8_t r;

    if (is_priv && !kmpu_en) {
        if (out_region) { *out_region = 0xFFu; }
        return true;
    }

    for (r = 0u; r < PLASMA_MPU_NUM_REGIONS; r++) {
        uint32_t b = 0u, l = 0u;
        plasma_arch_mpu_read_region(r, &b, &l);
        if ((b & MS32_MPU_EN) == 0u) {
            continue;
        }
        if ((page >= (b >> 8)) && (page <= (l >> 8))) {
            bool perm_ok = (is_priv || ((b & MS32_MPU_USER) != 0u)) && ((b & kind_mask) == kind_mask);
            if (out_region) { *out_region = r; }
            return perm_ok;
        }
    }

    if (out_region) { *out_region = 0xFu; }
    return is_priv && bg_kern_rwx;
}

void plasma_mpu_record_fault(uint32_t task_id, uint32_t fault_addr, uint32_t mpu_cfg) {
    g_mpu_fault_info.total_faults++;
    g_mpu_fault_info.last_task_id = task_id;
    g_mpu_fault_info.last_fault_addr = fault_addr;
    g_mpu_fault_info.last_fault_kind = (uint8_t)((mpu_cfg >> 4) & 0xFu);
    g_mpu_fault_info.last_fault_region = (uint8_t)((mpu_cfg >> 8) & 0xFu);
}

plasma_mpu_fault_info_t plasma_mpu_get_fault_info(void) {
    return g_mpu_fault_info;
}
