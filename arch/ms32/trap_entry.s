; =============================================================================
; Plasma RTOS - 144-Byte Preemptive Trap, CLIC IRQ & Lazy FPU Engine
; File: arch/ms32/trap_entry.s
;
; Implements exact MS32-EABI 36-word (144-byte, 16B-aligned) stack frame:
;   +0x00 EPC, +0x04 EPSW, +0x08 RA, +0x0C USP, +0x10 GP, +0x14 TP,
;   +0x18..0x80 GPRs (t0..t9, fp, s1..s10, a0..a5),
;   +0x84 ACC_LO, +0x88 ACC_HI, +0x8C PAD
;
; Guarantees zero user stack corruption via hardware AUTO_SP_SWAP.
; SPDX-License-Identifier: Apache-2.0
; =============================================================================

.equ CTX_EPC,             0
.equ CTX_EPSW,            4
.equ CTX_RA,              8
.equ CTX_USP,             12
.equ CTX_GP,              16
.equ CTX_TP,              20
.equ CTX_T0,              24
.equ CTX_T1,              28
.equ CTX_T2,              32
.equ CTX_FP,              36
.equ CTX_S1,              40
.equ CTX_A0,              44
.equ CTX_A1,              48
.equ CTX_A2,              52
.equ CTX_A3,              56
.equ CTX_A4,              60
.equ CTX_A5,              64
.equ CTX_S2,              68
.equ CTX_S3,              72
.equ CTX_S4,              76
.equ CTX_S5,              80
.equ CTX_S6,              84
.equ CTX_S7,              88
.equ CTX_S8,              92
.equ CTX_S9,              96
.equ CTX_T3,              100
.equ CTX_T4,              104
.equ CTX_T5,              108
.equ CTX_T6,              112
.equ CTX_T7,              116
.equ CTX_T8,              120
.equ CTX_S10,             124
.equ CTX_T9,              128
.equ CTX_ACC_LO,          132
.equ CTX_ACC_HI,          136
.equ CTX_PAD,             140
.equ CTX_FRAME_SIZE,      144

.equ PSW_FPU_EN,          0x00000004
.equ EXC_ILLEGAL_INSTR,   2
.equ EXC_SYSCALL,         8
.equ EXC_MPU_FAULT,       10
.equ EXT_MASK_F_BIT,      0x40
.equ OP_FLW,              0x30
.equ OP_FSW,              0x31
.equ OP_FP_R,             0x32
.equ FPU_CTX_WORDS,       33             ; f0..f31 + FCSR = 132 bytes

.bss
.balign 16
g_fpu_owner_tcb:  .word 0
g_fpu_ctx_pool:   .space 16 * 136        ; Up to 16 tasks x 136 B FPU state

.text
.global plasma_sync_trap_entry
.global plasma_irq_common
.global plasma_arch_start_first_task
.global plasma_restore_and_eret
.global plasma_fpu_reset_owner

; =============================================================================
; Synchronous Trap Entry (SYSCALL, MPU_FAULT, ILLEGAL_INSTR, BREAKPOINT, etc.)
; =============================================================================
plasma_sync_trap_entry:
    addi    sp, sp, -CTX_FRAME_SIZE
    sw      ra,  CTX_RA(sp)
    sw      gp,  CTX_GP(sp)
    sw      tp,  CTX_TP(sp)
    sw      t0,  CTX_T0(sp)
    sw      t1,  CTX_T1(sp)
    sw      t2,  CTX_T2(sp)
    sw      fp,  CTX_FP(sp)
    sw      s1,  CTX_S1(sp)
    sw      a0,  CTX_A0(sp)
    sw      a1,  CTX_A1(sp)
    sw      a2,  CTX_A2(sp)
    sw      a3,  CTX_A3(sp)
    sw      a4,  CTX_A4(sp)
    sw      a5,  CTX_A5(sp)
    sw      s2,  CTX_S2(sp)
    sw      s3,  CTX_S3(sp)
    sw      s4,  CTX_S4(sp)
    sw      s5,  CTX_S5(sp)
    sw      s6,  CTX_S6(sp)
    sw      s7,  CTX_S7(sp)
    sw      s8,  CTX_S8(sp)
    sw      s9,  CTX_S9(sp)
    sw      t3,  CTX_T3(sp)
    sw      t4,  CTX_T4(sp)
    sw      t5,  CTX_T5(sp)
    sw      t6,  CTX_T6(sp)
    sw      t7,  CTX_T7(sp)
    sw      t8,  CTX_T8(sp)
    sw      s10, CTX_S10(sp)
    sw      t9,  CTX_T9(sp)
    csrr    t0, epc
    csrr    t1, epsw
    csrr    t2, usp
    sw      t0,  CTX_EPC(sp)
    sw      t1,  CTX_EPSW(sp)
    sw      t2,  CTX_USP(sp)
    mfacclo t0
    mfacchi t1
    sw      t0,  CTX_ACC_LO(sp)
    sw      t1,  CTX_ACC_HI(sp)

    csrr    a0, ecause
    csrr    a1, etval
    mv      a2, sp

    ; Fast-path Lazy FPU check on EXC_ILLEGAL_INSTR (2) when F extension exists
    li      t0, EXC_ILLEGAL_INSTR
    bne     a0, t0, sync_not_fpu
    csrr    t1, ext_mask
    andi    t1, t1, EXT_MASK_F_BIT
    beqz    t1, sync_not_fpu
    srli    t0, a1, 26
    li      t1, OP_FLW
    beq     t0, t1, do_lazy_fpu
    li      t1, OP_FSW
    beq     t0, t1, do_lazy_fpu
    li      t1, OP_FP_R
    bne     t0, t1, sync_not_fpu

do_lazy_fpu:
    mv      a0, sp
    call    plasma_handle_lazy_fpu
    j       plasma_restore_and_eret

sync_not_fpu:
    call    plasma_sync_trap_dispatch
    j       plasma_restore_and_eret

; =============================================================================
; Shared CLIC Interrupt Entry (IRQ0 .. IRQ31)
; =============================================================================
plasma_irq_common:
    addi    sp, sp, -CTX_FRAME_SIZE
    sw      ra,  CTX_RA(sp)
    sw      gp,  CTX_GP(sp)
    sw      tp,  CTX_TP(sp)
    sw      t0,  CTX_T0(sp)
    sw      t1,  CTX_T1(sp)
    sw      t2,  CTX_T2(sp)
    sw      fp,  CTX_FP(sp)
    sw      s1,  CTX_S1(sp)
    sw      a0,  CTX_A0(sp)
    sw      a1,  CTX_A1(sp)
    sw      a2,  CTX_A2(sp)
    sw      a3,  CTX_A3(sp)
    sw      a4,  CTX_A4(sp)
    sw      a5,  CTX_A5(sp)
    sw      s2,  CTX_S2(sp)
    sw      s3,  CTX_S3(sp)
    sw      s4,  CTX_S4(sp)
    sw      s5,  CTX_S5(sp)
    sw      s6,  CTX_S6(sp)
    sw      s7,  CTX_S7(sp)
    sw      s8,  CTX_S8(sp)
    sw      s9,  CTX_S9(sp)
    sw      t3,  CTX_T3(sp)
    sw      t4,  CTX_T4(sp)
    sw      t5,  CTX_T5(sp)
    sw      t6,  CTX_T6(sp)
    sw      t7,  CTX_T7(sp)
    sw      t8,  CTX_T8(sp)
    sw      s10, CTX_S10(sp)
    sw      t9,  CTX_T9(sp)
    csrr    t0, epc
    csrr    t1, epsw
    csrr    t2, usp
    sw      t0,  CTX_EPC(sp)
    sw      t1,  CTX_EPSW(sp)
    sw      t2,  CTX_USP(sp)
    mfacclo t0
    mfacchi t1
    sw      t0,  CTX_ACC_LO(sp)
    sw      t1,  CTX_ACC_HI(sp)

    csrr    a0, irq_ack
    mv      a1, sp
    call    plasma_irq_dispatch
    j       plasma_restore_and_eret

; =============================================================================
; Launch First Task From Kernel Boot Context
; a0 = initial TCB pointer (tcb->kstack_sp at offset 0)
; =============================================================================
plasma_arch_start_first_task:
    mv      tp, a0
    lw      a0, 0(tp)
    ; fall through directly into plasma_restore_and_eret

; =============================================================================
; Common Context Restore & ERET
; a0 = kernel stack frame pointer (144-byte frame) to restore
; =============================================================================
plasma_restore_and_eret:
    mv      sp, a0
    lw      t0,  CTX_ACC_LO(sp)
    lw      t1,  CTX_ACC_HI(sp)
    mtacclo t0
    mtacchi t1
    lw      t0,  CTX_EPC(sp)
    lw      t1,  CTX_EPSW(sp)
    lw      t2,  CTX_USP(sp)
    csrw    epc, t0
    csrw    epsw, t1
    csrw    usp, t2
    lw      ra,  CTX_RA(sp)
    lw      gp,  CTX_GP(sp)
    lw      tp,  CTX_TP(sp)
    lw      t0,  CTX_T0(sp)
    lw      t1,  CTX_T1(sp)
    lw      t2,  CTX_T2(sp)
    lw      fp,  CTX_FP(sp)
    lw      s1,  CTX_S1(sp)
    lw      a0,  CTX_A0(sp)
    lw      a1,  CTX_A1(sp)
    lw      a2,  CTX_A2(sp)
    lw      a3,  CTX_A3(sp)
    lw      a4,  CTX_A4(sp)
    lw      a5,  CTX_A5(sp)
    lw      s2,  CTX_S2(sp)
    lw      s3,  CTX_S3(sp)
    lw      s4,  CTX_S4(sp)
    lw      s5,  CTX_S5(sp)
    lw      s6,  CTX_S6(sp)
    lw      s7,  CTX_S7(sp)
    lw      s8,  CTX_S8(sp)
    lw      s9,  CTX_S9(sp)
    lw      t3,  CTX_T3(sp)
    lw      t4,  CTX_T4(sp)
    lw      t5,  CTX_T5(sp)
    lw      t6,  CTX_T6(sp)
    lw      t7,  CTX_T7(sp)
    lw      t8,  CTX_T8(sp)
    lw      s10, CTX_S10(sp)
    lw      t9,  CTX_T9(sp)
    addi    sp, sp, CTX_FRAME_SIZE
    eret

; =============================================================================
; Lazy FPU State Switcher (only executed when EXT_MASK[6] == 1)
; a0 = frame_sp; returns a0 = frame_sp with EPSW.FPU_EN set
; =============================================================================
plasma_handle_lazy_fpu:
    addi    sp, sp, -16
    sw      ra, 12(sp)
    sw      s0, 8(sp)
    sw      s1, 4(sp)
    mv      s0, a0                         ; s0 = frame_sp

    ; Temporarily enable FPU_EN in kernel PSW to save/restore f0..f31 & FCSR
    csrsi   psw, PSW_FPU_EN

    call    plasma_sched_get_current       ; a0 = current TCB
    mv      s1, a0

    la      t0, g_fpu_owner_tcb
    lw      t1, 0(t0)
    beq     t1, s1, lazy_fpu_enable_task
    beqz    t1, lazy_fpu_load_new

    ; Save previous owner's f0..f31 + FCSR into its slot (task_id * 136)
    lw      t2, 56(t1)                     ; t1->task_id (offset 0x38)
    li      t3, 136
    mul     t2, t2, t3
    la      t3, g_fpu_ctx_pool
    add     t2, t3, t2
    fsw     f0,   0(t2)
    fsw     f1,   4(t2)
    fsw     f2,   8(t2)
    fsw     f3,  12(t2)
    fsw     f4,  16(t2)
    fsw     f5,  20(t2)
    fsw     f6,  24(t2)
    fsw     f7,  28(t2)
    fsw     f8,  32(t2)
    fsw     f9,  36(t2)
    fsw     f10, 40(t2)
    fsw     f11, 44(t2)
    fsw     f12, 48(t2)
    fsw     f13, 52(t2)
    fsw     f14, 56(t2)
    fsw     f15, 60(t2)
    fsw     f16, 64(t2)
    fsw     f17, 68(t2)
    fsw     f18, 72(t2)
    fsw     f19, 76(t2)
    fsw     f20, 80(t2)
    fsw     f21, 84(t2)
    fsw     f22, 88(t2)
    fsw     f23, 92(t2)
    fsw     f24, 96(t2)
    fsw     f25, 100(t2)
    fsw     f26, 104(t2)
    fsw     f27, 108(t2)
    fsw     f28, 112(t2)
    fsw     f29, 116(t2)
    fsw     f30, 120(t2)
    fsw     f31, 124(t2)
    csrr    t4, fcsr
    sw      t4,  128(t2)

    ; Disable FPU_EN in previous owner's saved EPSW so next FP use traps lazily
    lw      t5, 0(t1)                      ; old_owner->kstack_sp
    lw      t6, CTX_EPSW(t5)
    li      t4, PSW_FPU_EN
    nor     t4, t4, zero
    and     t6, t6, t4
    sw      t6, CTX_EPSW(t5)

lazy_fpu_load_new:
    lw      t2, 56(s1)                     ; s1->task_id
    li      t3, 136
    mul     t2, t2, t3
    la      t3, g_fpu_ctx_pool
    add     t2, t3, t2
    flw     f0,   0(t2)
    flw     f1,   4(t2)
    flw     f2,   8(t2)
    flw     f3,  12(t2)
    flw     f4,  16(t2)
    flw     f5,  20(t2)
    flw     f6,  24(t2)
    flw     f7,  28(t2)
    flw     f8,  32(t2)
    flw     f9,  36(t2)
    flw     f10, 40(t2)
    flw     f11, 44(t2)
    flw     f12, 48(t2)
    flw     f13, 52(t2)
    flw     f14, 56(t2)
    flw     f15, 60(t2)
    flw     f16, 64(t2)
    flw     f17, 68(t2)
    flw     f18, 72(t2)
    flw     f19, 76(t2)
    flw     f20, 80(t2)
    flw     f21, 84(t2)
    flw     f22, 88(t2)
    flw     f23, 92(t2)
    flw     f24, 96(t2)
    flw     f25, 100(t2)
    flw     f26, 104(t2)
    flw     f27, 108(t2)
    flw     f28, 112(t2)
    flw     f29, 116(t2)
    flw     f30, 120(t2)
    flw     f31, 124(t2)
    lw      t4,  128(t2)
    csrw    fcsr, t4

    la      t0, g_fpu_owner_tcb
    sw      s1, 0(t0)

lazy_fpu_enable_task:
    lw      t0, CTX_EPSW(s0)
    ori     t0, t0, PSW_FPU_EN
    sw      t0, CTX_EPSW(s0)

    mv      a0, s0
    lw      s1, 4(sp)
    lw      s0, 8(sp)
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

; Clear FPU owner if task is destroyed/restarted (a0 = tcb)
plasma_fpu_reset_owner:
    la      t0, g_fpu_owner_tcb
    lw      t1, 0(t0)
    bne     t1, a0, 1f
    sw      zero, 0(t0)
1:
    ret
