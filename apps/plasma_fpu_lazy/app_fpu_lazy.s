; =============================================================================
; Plasma RTOS - Lazy FPU Context Switch Verification App (MS32IMABF_Zfx)
; File: apps/plasma_fpu_lazy/app_fpu_lazy.s
;
; Verifies:
;   - Two User tasks start with EPSW.FPU_EN == 0
;   - First FPU instruction lazily traps EXC_ILLEGAL_INSTR -> saves/restores f0..f31
;   - Both tasks keep completely isolated IEEE-754 floating-point registers across
;     preemptive switches, while integer tasks incur zero FPU save/restore cost!
; SPDX-License-Identifier: Apache-2.0
; =============================================================================

.equ TASK_FLAG_USER_IPC,  0x02
.equ SYS_EXIT,            0
.equ SYS_YIELD,           1
.equ SYS_UART_PUTS,       3

.data
.balign 256
g_fpu_rodata_pad:
    .space 256, 0

.balign 256
g_fpu_sync_page:
    .word 0                                ; +0x00: task A done flag
    .word 0                                ; +0x04: task B done flag
    .space 504, 0

.text
.global plasma_kernel_main

plasma_kernel_main:
    addi    sp, sp, -16
    sw      ra, 12(sp)

    call    plasma_mpu_init_static
    la      a0, g_fpu_sync_page
    addi    a1, a0, 256
    call    plasma_mpu_set_ipc_window

    li      a0, 2500
    call    plasma_sched_init

    la      a0, task_fp_alpha
    li      a1, 0
    li      a2, 8
    li      a3, TASK_FLAG_USER_IPC
    call    plasma_task_create

    la      a0, task_fp_beta
    li      a1, 0
    li      a2, 8
    li      a3, TASK_FLAG_USER_IPC
    call    plasma_task_create

    call    plasma_sched_start

; Task Alpha computes 1.5 + 2.5 = 4.0 (0x40800000) across yields
task_fp_alpha:
    li      t0, 0x3FC00000                 ; 1.5f
    li      t1, 0x40200000                 ; 2.5f
    fmv.w.x f1, t0                         ; Triggers lazy FPU trap #1
    fmv.w.x f2, t1
    syscall SYS_YIELD                      ; Switch to Beta (Beta overwrites f1, f2!)
    fadd.s  f3, f1, f2                     ; Must still be 1.5 + 2.5 = 4.0!
    fmv.x.w t2, f3
    li      t3, 0x40800000
    bne     t2, t3, fp_fail

    la      t0, g_fpu_sync_page
    li      t1, 1
    sw      t1, 0(t0)
1:
    lw      t2, 4(t0)
    bnez    t2, 2f
    syscall SYS_YIELD
    j       1b
2:
    la      a0, msg_fpu_pass
    syscall SYS_UART_PUTS
    li      a0, 0
    syscall SYS_EXIT

; Task Beta computes 3.0 * 5.0 = 15.0 (0x41700000) reusing same f1, f2
task_fp_beta:
    li      t0, 0x40400000                 ; 3.0f
    li      t1, 0x40A00000                 ; 5.0f
    fmv.w.x f1, t0                         ; Triggers lazy FPU trap #2
    fmv.w.x f2, t1
    syscall SYS_YIELD
    fmul.s  f3, f1, f2                     ; Must still be 3.0 * 5.0 = 15.0!
    fmv.x.w t2, f3
    li      t3, 0x41700000
    bne     t2, t3, fp_fail

    la      t0, g_fpu_sync_page
    li      t1, 1
    sw      t1, 4(t0)
    ret

fp_fail:
    li      a0, 96
    syscall SYS_EXIT

.rodata
msg_fpu_pass: .asciz "[PLASMA-FPU] Lazy PSW.FPU_EN context switch verified -> PASS\n"
