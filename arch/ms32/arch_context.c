/*
 * Plasma RTOS — Manuscript-32 (MS32) + Nucleus SoC Architecture Backend
 * SPDX-License-Identifier: Apache-2.0
 */
#include "../../include/plasma_arch.h"
#include "../../include/plasma_kernel.h"

#ifndef PLASMA_HOST_SIM

extern void plasma_task_return_trampoline(void);

uint32_t plasma_arch_csr_read(uint16_t csr_addr) {
    uint32_t val = 0u;
    switch (csr_addr) {
        case MS32_CSR_ISA_ID:     val = ms32_csrr(MS32_CSR_ISA_ID); break;
        case MS32_CSR_EXT_MASK:   val = ms32_csrr(MS32_CSR_EXT_MASK); break;
        case MS32_CSR_HART_ID:    val = ms32_csrr(MS32_CSR_HART_ID); break;
        case MS32_CSR_PSW:        val = ms32_csrr(MS32_CSR_PSW); break;
        case MS32_CSR_EPSW:       val = ms32_csrr(MS32_CSR_EPSW); break;
        case MS32_CSR_EPC:        val = ms32_csrr(MS32_CSR_EPC); break;
        case MS32_CSR_ECAUSE:     val = ms32_csrr(MS32_CSR_ECAUSE); break;
        case MS32_CSR_ETVAL:      val = ms32_csrr(MS32_CSR_ETVAL); break;
        case MS32_CSR_IRQ_EN:     val = ms32_csrr(MS32_CSR_IRQ_EN); break;
        case MS32_CSR_IRQ_PEND:   val = ms32_csrr(MS32_CSR_IRQ_PEND); break;
        case MS32_CSR_IRQ_ACK:    val = ms32_csrr(MS32_CSR_IRQ_ACK); break;
        case MS32_CSR_TIME:       val = ms32_csrr(MS32_CSR_TIME); break;
        case MS32_CSR_TIMEH:      val = ms32_csrr(MS32_CSR_TIMEH); break;
        case MS32_CSR_CYCLE:      val = ms32_csrr(MS32_CSR_CYCLE); break;
        case MS32_CSR_CYCLEH:     val = ms32_csrr(MS32_CSR_CYCLEH); break;
        case MS32_CSR_INSTRET:    val = ms32_csrr(MS32_CSR_INSTRET); break;
        case MS32_CSR_INSTRETH:   val = ms32_csrr(MS32_CSR_INSTRETH); break;
        case MS32_CSR_MPU_CFG:    val = ms32_csrr(MS32_CSR_MPU_CFG); break;
        default: break;
    }
    return val;
}

void plasma_arch_csr_write(uint16_t csr_addr, uint32_t value) {
    switch (csr_addr) {
        case MS32_CSR_PSW:      ms32_csrw(MS32_CSR_PSW, value); break;
        case MS32_CSR_EPSW:     ms32_csrw(MS32_CSR_EPSW, value); break;
        case MS32_CSR_EPC:      ms32_csrw(MS32_CSR_EPC, value); break;
        case MS32_CSR_VTBASE:   ms32_csrw(MS32_CSR_VTBASE, value); break;
        case MS32_CSR_KSP:      ms32_csrw(MS32_CSR_KSP, value); break;
        case MS32_CSR_USP:      ms32_csrw(MS32_CSR_USP, value); break;
        case MS32_CSR_IRQ_EN:   ms32_csrw(MS32_CSR_IRQ_EN, value); break;
        case MS32_CSR_IRQ_PEND: ms32_csrw(MS32_CSR_IRQ_PEND, value); break;
        case MS32_CSR_TIMECMP:  ms32_csrw(MS32_CSR_TIMECMP, value); break;
        case MS32_CSR_TIMECMPH: ms32_csrw(MS32_CSR_TIMECMPH, value); break;
        default: break;
    }
}

void plasma_arch_csr_set(uint16_t csr_addr, uint32_t mask) {
    if (csr_addr == MS32_CSR_PSW) {
        ms32_csrs(MS32_CSR_PSW, mask);
    } else if (csr_addr == MS32_CSR_IRQ_PEND) {
        ms32_csrs(MS32_CSR_IRQ_PEND, mask);
    } else if (csr_addr == MS32_CSR_IRQ_EN) {
        ms32_csrs(MS32_CSR_IRQ_EN, mask);
    }
}

void plasma_arch_csr_clear(uint16_t csr_addr, uint32_t mask) {
    if (csr_addr == MS32_CSR_PSW) {
        ms32_csrc(MS32_CSR_PSW, mask);
    } else if (csr_addr == MS32_CSR_IRQ_PEND) {
        ms32_csrc(MS32_CSR_IRQ_PEND, mask);
    } else if (csr_addr == MS32_CSR_IRQ_EN) {
        ms32_csrc(MS32_CSR_IRQ_EN, mask);
    }
}

uint32_t plasma_arch_irq_mask_to(uint8_t ceiling_prio) {
    uint32_t old_psw = ms32_csrr(MS32_CSR_PSW);
    uint32_t cur_thresh = (old_psw & MS32_PSW_PRIO_MASK) >> MS32_PSW_PRIO_SHIFT;
    if ((uint32_t)ceiling_prio > cur_thresh) {
        uint32_t next_psw = (old_psw & ~MS32_PSW_PRIO_MASK) |
                            (((uint32_t)ceiling_prio & 0xFu) << MS32_PSW_PRIO_SHIFT);
        ms32_csrw(MS32_CSR_PSW, next_psw);
    }
    return old_psw;
}

void plasma_arch_irq_restore(uint32_t saved_psw) {
    ms32_csrw(MS32_CSR_PSW, saved_psw);
}

void plasma_arch_trigger_pendsv(void) {
    ms32_csrs(MS32_CSR_IRQ_PEND, 1u << MS32_IRQ_SW);
}

void plasma_arch_clear_pendsv(void) {
    ms32_csrc(MS32_CSR_IRQ_PEND, 1u << MS32_IRQ_SW);
}

uint64_t plasma_arch_time_get(void) {
    uint32_t hi1, lo, hi2;
    do {
        hi1 = ms32_csrr(MS32_CSR_TIMEH);
        lo  = ms32_csrr(MS32_CSR_TIME);
        hi2 = ms32_csrr(MS32_CSR_TIMEH);
    } while (hi1 != hi2);
    return ((uint64_t)hi1 << 32) | (uint64_t)lo;
}

void plasma_arch_timer_program_next(uint64_t next_tick) {
    ms32_csrw(MS32_CSR_TIMECMP, 0xFFFFFFFFu);
    ms32_csrw(MS32_CSR_TIMECMPH, (uint32_t)(next_tick >> 32));
    ms32_csrw(MS32_CSR_TIMECMP, (uint32_t)(next_tick & 0xFFFFFFFFu));
}

void plasma_arch_wfi(void) {
    ms32_wfi();
}

void plasma_arch_mpu_write_region(uint8_t region_idx, uint32_t base_reg, uint32_t limit_reg) {
    switch (region_idx & 7u) {
        case 0u: ms32_csrw(MS32_CSR_MPU_LIMIT0, limit_reg); ms32_csrw(MS32_CSR_MPU_BASE0, base_reg); break;
        case 1u: ms32_csrw(MS32_CSR_MPU_LIMIT1, limit_reg); ms32_csrw(MS32_CSR_MPU_BASE1, base_reg); break;
        case 2u: ms32_csrw(MS32_CSR_MPU_LIMIT2, limit_reg); ms32_csrw(MS32_CSR_MPU_BASE2, base_reg); break;
        case 3u: ms32_csrw(MS32_CSR_MPU_LIMIT3, limit_reg); ms32_csrw(MS32_CSR_MPU_BASE3, base_reg); break;
        case 4u: ms32_csrw(MS32_CSR_MPU_LIMIT4, limit_reg); ms32_csrw(MS32_CSR_MPU_BASE4, base_reg); break;
        case 5u: ms32_csrw(MS32_CSR_MPU_LIMIT5, limit_reg); ms32_csrw(MS32_CSR_MPU_BASE5, base_reg); break;
        case 6u: ms32_csrw(MS32_CSR_MPU_LIMIT6, limit_reg); ms32_csrw(MS32_CSR_MPU_BASE6, base_reg); break;
        default: ms32_csrw(MS32_CSR_MPU_LIMIT7, limit_reg); ms32_csrw(MS32_CSR_MPU_BASE7, base_reg); break;
    }
}

void plasma_arch_mpu_read_region(uint8_t region_idx, uint32_t *out_base, uint32_t *out_limit) {
    uint32_t b = 0u, l = 0u;
    switch (region_idx & 7u) {
        case 0u: b = ms32_csrr(MS32_CSR_MPU_BASE0); l = ms32_csrr(MS32_CSR_MPU_LIMIT0); break;
        case 1u: b = ms32_csrr(MS32_CSR_MPU_BASE1); l = ms32_csrr(MS32_CSR_MPU_LIMIT1); break;
        case 2u: b = ms32_csrr(MS32_CSR_MPU_BASE2); l = ms32_csrr(MS32_CSR_MPU_LIMIT2); break;
        case 3u: b = ms32_csrr(MS32_CSR_MPU_BASE3); l = ms32_csrr(MS32_CSR_MPU_LIMIT3); break;
        case 4u: b = ms32_csrr(MS32_CSR_MPU_BASE4); l = ms32_csrr(MS32_CSR_MPU_LIMIT4); break;
        case 5u: b = ms32_csrr(MS32_CSR_MPU_BASE5); l = ms32_csrr(MS32_CSR_MPU_LIMIT5); break;
        case 6u: b = ms32_csrr(MS32_CSR_MPU_BASE6); l = ms32_csrr(MS32_CSR_MPU_LIMIT6); break;
        default: b = ms32_csrr(MS32_CSR_MPU_BASE7); l = ms32_csrr(MS32_CSR_MPU_LIMIT7); break;
    }
    if (out_base) { *out_base = b; }
    if (out_limit) { *out_limit = l; }
}

void plasma_arch_mpu_inv(void) {
    ms32_mpu_inv();
}

uint32_t plasma_arch_clz32(uint32_t val) {
    return ms32_clz(val);
}

uint32_t plasma_arch_amo_swap(volatile uint32_t *addr, uint32_t val) {
    return ms32_amo_swap(addr, val);
}

uint32_t plasma_arch_amo_add(volatile uint32_t *addr, uint32_t val) {
    return ms32_amo_add(addr, val);
}

uint32_t plasma_arch_lr_w(volatile uint32_t *addr) {
    return ms32_lr_w(addr);
}

uint32_t plasma_arch_sc_w(volatile uint32_t *addr, uint32_t val) {
    return ms32_sc_w(addr, val);
}

uint32_t plasma_arch_mmio_read32(uint32_t addr) {
    return NUCLEUS_REG32(addr);
}

void plasma_arch_mmio_write32(uint32_t addr, uint32_t val) {
    NUCLEUS_REG32(addr) = val;
}

void plasma_arch_init_task(plasma_tcb_t *tcb, void (*entry)(void *), void *arg,
                           uint32_t user_stack_top, uint32_t kernel_stack_top, uint32_t flags) {
    uint32_t *frame;
    uint32_t i;
    uint32_t ktop = kernel_stack_top & ~0xFu;
    uint32_t utop = user_stack_top & ~0xFu;

    tcb->kstack_top = ktop;
    tcb->entry_addr = (uint32_t)(uintptr_t)entry;
    tcb->usp_init   = utop;
    tcb->flags      = flags;

    frame = (uint32_t *)(uintptr_t)(ktop - MS32_CTX_FRAME_SIZE);
    for (i = 0u; i < (MS32_CTX_FRAME_SIZE / 4u); i++) {
        frame[i] = 0u;
    }

    frame[MS32_CTX_EPC / 4u]  = (uint32_t)(uintptr_t)entry;
    frame[MS32_CTX_EPSW / 4u] = ((flags & PLASMA_TASK_FLAG_KERNEL) != 0u)
                                ? (MS32_PSW_PRIV | MS32_PSW_IE | MS32_PSW_AUTO_SP)
                                : (MS32_PSW_IE | MS32_PSW_MPU_EN | MS32_PSW_AUTO_SP);
    frame[MS32_CTX_RA / 4u]   = (uint32_t)(uintptr_t)plasma_task_return_trampoline;
    frame[MS32_CTX_USP / 4u]  = utop;
    frame[MS32_CTX_TP / 4u]   = (uint32_t)(uintptr_t)tcb;
    frame[MS32_CTX_A0 / 4u]   = (uint32_t)(uintptr_t)arg;

    tcb->kstack_sp = (uint32_t)(uintptr_t)frame;
}

#endif /* !PLASMA_HOST_SIM */
