; =============================================================================
; Plasma RTOS - O(1) CLZ 32-Priority Scheduler, 16 TCBs, Stack Canaries & Self-Healing
; File: kernel/asm/plasma_sched.s
;
; 64-byte Task Control Block (plasma_tcb_t) Layout (matches include/plasma_kernel.h):
;   +0x00 ( 0) kstack_sp     (saved kernel 144B context frame pointer)
;   +0x04 ( 4) kstack_top    (16B-aligned kernel stack ceiling for KSP)
;   +0x08 ( 8) priority      (0=Idle .. 31=Highest)
;   +0x0C (12) state         (0=FREE, 1=READY, 2=RUNNING, 3=SLEEPING, 4=BLOCKED, 5=FAULTED, 6=DEAD)
;   +0x10 (16) wake_tick_lo  (64-bit wakeup tick low word)
;   +0x14 (20) wake_tick_hi  (64-bit wakeup tick high word)
;   +0x18 (24) mpu_base3     (Dynamic User Stack Base + attrs)
;   +0x1C (28) mpu_limit3    (Dynamic User Stack Inclusive Limit)
;   +0x20 (32) mpu_base4     (Dynamic Private Data Base + attrs)
;   +0x24 (36) mpu_limit4    (Dynamic Private Data Limit)
;   +0x28 (40) entry_addr    (Task initial PC — used for self-healing fault restart)
;   +0x2C (44) usp_init      (Task initial 16B-aligned User SP)
;   +0x30 (48) fault_count   (MPU fault counter)
;   +0x34 (52) run_ticks     (Total ticks executed)
;   +0x38 (56) task_id       (0 .. MAX_TASKS-1)
;   +0x3C (60) flags         (bit0=kernel, bit1=allow_ipc, bit2=auto_restart)
; SPDX-License-Identifier: Apache-2.0
; =============================================================================

.equ MAX_TASKS,            16
.equ TCB_SIZE,             64
.equ KSTACK_BYTES,         384
.equ USTACK_BYTES,         512             ; Lower 256B = Guard Page, Upper 256B = User RW Stack
.equ STACK_CANARY,         0xA55AA55A

.equ TCB_KSTACK_SP,        0
.equ TCB_KSTACK_TOP,       4
.equ TCB_PRIORITY,         8
.equ TCB_STATE,            12
.equ TCB_WAKE_LO,          16
.equ TCB_WAKE_HI,          20
.equ TCB_MPU_BASE3,        24
.equ TCB_MPU_LIMIT3,       28
.equ TCB_MPU_BASE4,        32
.equ TCB_MPU_LIMIT4,       36
.equ TCB_ENTRY,            40
.equ TCB_USP_INIT,         44
.equ TCB_FAULT_CNT,        48
.equ TCB_RUN_TICKS,        52
.equ TCB_TASK_ID,          56
.equ TCB_FLAGS,            60

.equ STATE_FREE,           0
.equ STATE_READY,          1
.equ STATE_RUNNING,        2
.equ STATE_SLEEPING,       3
.equ STATE_BLOCKED,        4
.equ STATE_FAULTED,        5
.equ STATE_DEAD,           6

.equ TASK_FLAG_KERNEL,     1
.equ TASK_FLAG_ALLOW_IPC,  2
.equ TASK_FLAG_RESTART,    4

.equ CTX_EPC,              0
.equ CTX_EPSW,             4
.equ CTX_RA,               8
.equ CTX_USP,              12
.equ CTX_GP,               16
.equ CTX_TP,               20
.equ CTX_A0,               44
.equ CTX_FRAME_SIZE,       144

.equ PSW_USER_TASK,        0x0000001A      ; IE | MPU_EN | AUTO_SP (PRIV=0)
.equ PSW_KERN_TASK,        0x00000013      ; PRIV | IE | AUTO_SP (PRIV=1)
.equ MPU_USER_RW,          0x17            ; EN | R | W | USER
.equ TICK_CYCLES,          2500

.bss
.balign 256
g_tcb_pool:         .space MAX_TASKS * TCB_SIZE
g_kstack_pool:      .space MAX_TASKS * KSTACK_BYTES
.balign 256
g_ustack_pool:      .space MAX_TASKS * USTACK_BYTES + 256
g_current_tcb:      .word 0
g_idle_tcb:         .word 0
g_ready_bitmap:     .word 0
g_prio_head_idx:    .space 32 * 4
g_tick_lo:          .word 0
g_tick_hi:          .word 0
g_tick_cycles:      .word 0
g_ctx_switches:     .word 0
g_idle_entries:     .word 0

.text
.global plasma_sched_init
.global plasma_task_create
.global plasma_sched_start
.global plasma_sched_tick_isr
.global plasma_sched_switch_isr
.global plasma_sched_yield_current
.global plasma_sched_sleep_current
.global plasma_sched_exit_current
.global plasma_sched_fault_handle
.global plasma_sched_quarantine_current
.global plasma_sched_get_current
.global plasma_sched_get_ticks
.global plasma_sched_pick_highest
.global plasma_sched_get_bitmap
.global plasma_sched_get_idle_tcb
.global plasma_sched_get_ctx_switches
.global plasma_sched_get_idle_entries
.global plasma_diag_current_ustack_used

; =============================================================================
; Initialize scheduler structures & spawn Priority-0 Kernel Idle Task
; a0 = optional tick_cycles (0 -> default TICK_CYCLES)
; =============================================================================
plasma_sched_init:
    addi    sp, sp, -16
    sw      ra, 12(sp)

    bnez    a0, 1f
    li      a0, TICK_CYCLES
1:
    la      t0, g_tick_cycles
    sw      a0, 0(t0)

    la      t0, g_tick_lo
    sw      zero, 0(t0)
    la      t0, g_tick_hi
    sw      zero, 0(t0)
    la      t0, g_ready_bitmap
    sw      zero, 0(t0)
    la      t0, g_ctx_switches
    sw      zero, 0(t0)
    la      t0, g_idle_entries
    sw      zero, 0(t0)

    la      t0, g_tcb_pool
    li      t1, MAX_TASKS * TCB_SIZE
2:
    beqz    t1, 3f
    sw      zero, 0(t0)
    addi    t0, t0, 4
    addi    t1, t1, -4
    j       2b
3:
    la      a0, plasma_idle_task_entry
    li      a1, 0
    li      a2, 0
    li      a3, TASK_FLAG_KERNEL
    call    plasma_task_create
    la      t0, g_idle_tcb
    sw      a0, 0(t0)

    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

; Internal helper: build initial 144B trap frame on t0->kstack_top
; Inputs: a0 = tcb*, a1 = arg0
init_tcb_trap_frame:
    lw      t0, TCB_KSTACK_TOP(a0)
    addi    t1, t0, -CTX_FRAME_SIZE
    li      t2, 0
1:
    li      t3, CTX_FRAME_SIZE
    bgeu    t2, t3, 2f
    add     t3, t1, t2
    sw      zero, 0(t3)
    addi    t2, t2, 4
    j       1b
2:
    lw      t2, TCB_ENTRY(a0)
    sw      t2, CTX_EPC(t1)
    lw      t2, TCB_FLAGS(a0)
    andi    t2, t2, TASK_FLAG_KERNEL
    beqz    t2, 3f
    li      t3, PSW_KERN_TASK
    j       4f
3:
    li      t3, PSW_USER_TASK
4:
    sw      t3, CTX_EPSW(t1)
    lw      t2, TCB_USP_INIT(a0)
    sw      t2, CTX_USP(t1)
    sw      a0, CTX_TP(t1)
    sw      a1, CTX_A0(t1)
    la      t2, __global_pointer$
    sw      t2, CTX_GP(t1)
    la      t2, plasma_task_return_trampoline
    sw      t2, CTX_RA(t1)
    sw      t1, TCB_KSTACK_SP(a0)
    ret

; =============================================================================
; Create a task in g_tcb_pool (paints 0xA55AA55A stack canaries!)
; a0 = entry_addr, a1 = arg0, a2 = priority (0..31), a3 = flags
; Returns a0 = TCB pointer (or 0 if pool full)
; =============================================================================
plasma_task_create:
    addi    sp, sp, -32
    sw      ra, 28(sp)
    sw      s0, 24(sp)
    sw      s1, 20(sp)
    sw      s2, 16(sp)
    sw      s3, 12(sp)

    mv      s0, a0
    mv      s1, a1
    andi    s2, a2, 31
    mv      s3, a3

    la      t0, g_tcb_pool
    li      t1, 0
1:
    li      t2, MAX_TASKS
    bgeu    t1, t2, create_fail
    lw      t3, TCB_STATE(t0)
    beqz    t3, found_slot
    addi    t0, t0, TCB_SIZE
    addi    t1, t1, 1
    j       1b

found_slot:
    sw      t1, TCB_TASK_ID(t0)
    sw      s2, TCB_PRIORITY(t0)
    sw      s0, TCB_ENTRY(t0)
    sw      s3, TCB_FLAGS(t0)
    sw      zero, TCB_FAULT_CNT(t0)
    sw      zero, TCB_RUN_TICKS(t0)
    sw      zero, TCB_WAKE_LO(t0)
    sw      zero, TCB_WAKE_HI(t0)
    sw      zero, TCB_MPU_BASE4(t0)
    sw      zero, TCB_MPU_LIMIT4(t0)

    addi    t2, t1, 1
    li      t3, KSTACK_BYTES
    mul     t2, t2, t3
    la      t3, g_kstack_pool
    add     t2, t3, t2
    srli    t2, t2, 4
    slli    t2, t2, 4
    sw      t2, TCB_KSTACK_TOP(t0)

    ; 256B-aligned user stack [guard: 256B | active stack: 256B]
    li      t3, USTACK_BYTES
    mul     t3, t1, t3
    la      t4, g_ustack_pool
    addi    t4, t4, 255
    srli    t4, t4, 8
    slli    t4, t4, 8
    add     t3, t4, t3
    addi    t4, t3, 256                    ; Active user stack base (256B)
    addi    t5, t3, USTACK_BYTES
    srli    t5, t5, 4
    slli    t5, t5, 4
    sw      t5, TCB_USP_INIT(t0)

    ; Paint 256B active user stack with STACK_CANARY (0xA55AA55A)
    li      a4, STACK_CANARY
    mv      a5, t4
paint_u:
    bgeu    a5, t5, paint_done
    sw      a4, 0(a5)
    addi    a5, a5, 4
    j       paint_u
paint_done:

    ori     t6, t4, MPU_USER_RW
    sw      t6, TCB_MPU_BASE3(t0)
    sw      t4, TCB_MPU_LIMIT3(t0)

    mv      a0, t0
    mv      a1, s1
    mv      s0, t0                         ; preserve TCB* across helper
    call    init_tcb_trap_frame

    li      t3, STATE_READY
    sw      t3, TCB_STATE(s0)
    li      t4, 1
    sll     t4, t4, s2
    la      t5, g_ready_bitmap
    lw      t3, 0(t5)
    or      t3, t3, t4
    sw      t3, 0(t5)

    mv      a0, s0
    j       create_done

create_fail:
    li      a0, 0
create_done:
    lw      s3, 12(sp)
    lw      s2, 16(sp)
    lw      s1, 20(sp)
    lw      s0, 24(sp)
    lw      ra, 28(sp)
    addi    sp, sp, 32
    ret

plasma_sched_pick_highest:
    beqz    a0, 1f
    clz     t0, a0
    li      t1, 31
    sub     a0, t1, t0
    ret
1:
    li      a0, -1
    ret

sched_pick_next_tcb:
    addi    sp, sp, -16
    sw      ra, 12(sp)

    la      t0, g_ready_bitmap
    lw      t1, 0(t0)
    beqz    t1, use_idle_tcb

    clz     t2, t1
    li      t3, 31
    sub     t2, t3, t2

    la      t3, g_prio_head_idx
    slli    t4, t2, 2
    add     t3, t3, t4
    lw      t4, 0(t3)
    li      t5, 1
rr_loop:
    add     t6, t4, t5
    andi    t6, t6, 15                     ; (last + step) % 16
    li      a1, TCB_SIZE
    mul     a2, t6, a1
    la      a3, g_tcb_pool
    add     a0, a3, a2
    lw      a4, TCB_STATE(a0)
    li      a5, STATE_READY
    bne     a4, a5, rr_next
    lw      a4, TCB_PRIORITY(a0)
    bne     a4, t2, rr_next

    sw      t6, 0(t3)
    j       pick_done

rr_next:
    addi    t5, t5, 1
    li      a4, MAX_TASKS
    bleu    t5, a4, rr_loop

use_idle_tcb:
    la      t0, g_idle_tcb
    lw      a0, 0(t0)
pick_done:
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

sched_sync_prio_bit:
    la      t0, g_tcb_pool
    li      t1, 0
    li      t2, 0
1:
    li      t3, MAX_TASKS
    bgeu    t1, t3, 2f
    lw      t4, TCB_STATE(t0)
    li      t5, STATE_READY
    beq     t4, t5, 3f
    li      t5, STATE_RUNNING
    bne     t4, t5, 4f
3:
    lw      t4, TCB_PRIORITY(t0)
    bne     t4, a0, 4f
    li      t2, 1
    j       2f
4:
    addi    t0, t0, TCB_SIZE
    addi    t1, t1, 1
    j       1b
2:
    la      t0, g_ready_bitmap
    lw      t1, 0(t0)
    li      t3, 1
    sll     t3, t3, a0
    beqz    t2, clear_bit
    or      t1, t1, t3
    sw      t1, 0(t0)
    ret
clear_bit:
    nor     t3, t3, zero
    and     t1, t1, t3
    sw      t1, 0(t0)
    ret

plasma_sched_start:
    call    sched_pick_next_tcb
    mv      s0, a0
    li      t0, STATE_RUNNING
    sw      t0, TCB_STATE(s0)
    la      t1, g_current_tcb
    sw      s0, 0(t1)

    mv      a0, s0
    call    plasma_mpu_switch_task

    la      t0, g_tick_cycles
    lw      a0, 0(t0)
    call    sched_arm_timecmp_delta
    li      t0, 0x83
    csrw    irq_en, t0

    mv      a0, s0
    j       plasma_arch_start_first_task

sched_arm_timecmp_delta:
    rdtimeh t1
    rdtime  t0
    rdtimeh t2
    bne     t1, t2, sched_arm_timecmp_delta
    add     t3, t0, a0
    sltu    t4, t3, t0
    add     t1, t1, t4
    li      t5, -1
    csrw    timecmp, t5
    csrw    timecmph, t1
    csrw    timecmp, t3
    ret

plasma_sched_tick_isr:
    addi    sp, sp, -16
    sw      ra, 12(sp)
    sw      s0, 8(sp)
    mv      s0, a0

    la      t0, g_tick_cycles
    lw      a0, 0(t0)
    call    sched_arm_timecmp_delta

    la      t0, g_tick_lo
    lw      t1, 0(t0)
    addi    t1, t1, 1
    sw      t1, 0(t0)
    bnez    t1, 1f
    la      t2, g_tick_hi
    lw      t3, 0(t2)
    addi    t3, t3, 1
    sw      t3, 0(t2)
1:
    la      t0, g_current_tcb
    lw      t2, 0(t0)
    beqz    t2, 2f
    lw      t3, TCB_RUN_TICKS(t2)
    addi    t3, t3, 1
    sw      t3, TCB_RUN_TICKS(t2)
2:
    la      t4, g_tick_hi
    lw      t5, 0(t4)
    la      t4, g_tcb_pool
    li      t6, 0
wake_loop:
    li      a2, MAX_TASKS
    bgeu    t6, a2, wake_done
    lw      a3, TCB_STATE(t4)
    li      a4, STATE_SLEEPING
    bne     a3, a4, wake_next
    lw      a3, TCB_WAKE_HI(t4)
    bltu    t5, a3, wake_next
    bgtu    t5, a3, do_wake
    lw      a3, TCB_WAKE_LO(t4)
    bltu    t1, a3, wake_next
do_wake:
    li      a3, STATE_READY
    sw      a3, TCB_STATE(t4)
    lw      a3, TCB_PRIORITY(t4)
    li      a4, 1
    sll     a4, a4, a3
    la      a5, g_ready_bitmap
    lw      a2, 0(a5)
    or      a2, a2, a4
    sw      a2, 0(a5)
wake_next:
    addi    t4, t4, TCB_SIZE
    addi    t6, t6, 1
    j       wake_loop
wake_done:
    csrsi   irq_pend, 2

    mv      a0, s0
    lw      s0, 8(sp)
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

plasma_sched_switch_isr:
    addi    sp, sp, -16
    sw      ra, 12(sp)
    sw      s0, 8(sp)
    sw      s1, 4(sp)
    mv      s0, a0

    csrci   irq_pend, 2

    la      t0, g_current_tcb
    lw      s1, 0(t0)
    beqz    s1, 1f

    sw      s0, TCB_KSTACK_SP(s1)
    lw      t1, TCB_STATE(s1)
    li      t2, STATE_RUNNING
    bne     t1, t2, 1f
    li      t2, STATE_READY
    sw      t2, TCB_STATE(s1)
1:
    call    sched_pick_next_tcb
    mv      s0, a0
    beq     s0, s1, 2f
    la      t0, g_ctx_switches
    lw      t1, 0(t0)
    addi    t1, t1, 1
    sw      t1, 0(t0)
2:
    li      t0, STATE_RUNNING
    sw      t0, TCB_STATE(s0)
    la      t1, g_current_tcb
    sw      s0, 0(t1)

    mv      a0, s0
    call    plasma_mpu_switch_task

    lw      a0, TCB_KSTACK_SP(s0)
    lw      s1, 4(sp)
    lw      s0, 8(sp)
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

plasma_sched_yield_current:
    addi    sp, sp, -16
    sw      ra, 12(sp)
    mv      t0, a0
    la      t1, g_current_tcb
    lw      t2, 0(t1)
    sw      t0, TCB_KSTACK_SP(t2)
    li      t3, STATE_READY
    sw      t3, TCB_STATE(t2)
    call    plasma_sched_switch_isr
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

plasma_sched_sleep_current:
    addi    sp, sp, -16
    sw      ra, 12(sp)
    sw      s0, 8(sp)
    mv      s0, a0

    la      t0, g_current_tcb
    lw      t1, 0(t0)
    sw      s0, TCB_KSTACK_SP(t1)

    la      t2, g_tick_lo
    lw      t3, 0(t2)
    la      t4, g_tick_hi
    lw      t5, 0(t4)
    add     a2, t3, a1
    sltu    a3, a2, t3
    add     t5, t5, a3
    sw      a2, TCB_WAKE_LO(t1)
    sw      t5, TCB_WAKE_HI(t1)

    li      t2, STATE_SLEEPING
    sw      t2, TCB_STATE(t1)
    lw      a0, TCB_PRIORITY(t1)
    call    sched_sync_prio_bit

    mv      a0, s0
    call    plasma_sched_switch_isr
    lw      s0, 8(sp)
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

plasma_sched_exit_current:
    addi    sp, sp, -16
    sw      ra, 12(sp)
    sw      s0, 8(sp)
    mv      s0, a0
    la      t0, g_current_tcb
    lw      a0, 0(t0)
    call    plasma_fpu_reset_owner
    la      t0, g_current_tcb
    lw      t1, 0(t0)
    li      t2, STATE_DEAD
    sw      t2, TCB_STATE(t1)
    lw      a0, TCB_PRIORITY(t1)
    call    sched_sync_prio_bit
    mv      a0, s0
    call    plasma_sched_switch_isr
    lw      s0, 8(sp)
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

; Self-healing vs Quarantine MPU Fault Handler
; a0 = frame_sp; if TASK_FLAG_RESTART is set and fault_count == 1, restart task cleanly!
plasma_sched_fault_handle:
    addi    sp, sp, -16
    sw      ra, 12(sp)
    sw      s0, 8(sp)
    sw      s1, 4(sp)
    mv      s0, a0

    la      t0, g_current_tcb
    lw      s1, 0(t0)
    mv      a0, s1
    call    plasma_fpu_reset_owner

    lw      t2, TCB_FAULT_CNT(s1)
    addi    t2, t2, 1
    sw      t2, TCB_FAULT_CNT(s1)

    lw      t3, TCB_FLAGS(s1)
    andi    t3, t3, TASK_FLAG_RESTART
    beqz    t3, do_quarantine
    li      t4, 2
    bgeu    t2, t4, do_quarantine            ; Prevent infinite restart loop if task faults twice

    ; Reconstruct clean 144B entry frame & pass fault_count in a0 so task knows it recovered
    mv      a0, s1
    mv      a1, t2                         ; arg0 = fault_count (1)
    call    init_tcb_trap_frame
    li      t0, STATE_READY
    sw      t0, TCB_STATE(s1)
    lw      a0, TCB_KSTACK_SP(s1)
    call    plasma_sched_switch_isr
    j       fault_done

do_quarantine:
    li      t2, STATE_FAULTED
    sw      t2, TCB_STATE(s1)
    lw      a0, TCB_PRIORITY(s1)
    call    sched_sync_prio_bit
    mv      a0, s0
    call    plasma_sched_switch_isr
fault_done:
    lw      s1, 4(sp)
    lw      s0, 8(sp)
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

plasma_sched_quarantine_current:
    j       plasma_sched_fault_handle

; Measure current task's 256B User stack high-water usage by scanning 0xA55AA55A canary
plasma_diag_current_ustack_used:
    la      t0, g_current_tcb
    lw      t1, 0(t0)
    lw      t2, TCB_MPU_BASE3(t1)
    srli    t2, t2, 8
    slli    t2, t2, 8                      ; 256B page base
    addi    t3, t2, 256                    ; top
    li      t4, STACK_CANARY
    li      t5, 0                          ; untouched bytes
1:
    bgeu    t2, t3, 2f
    lw      t6, 0(t2)
    bne     t6, t4, 2f
    addi    t5, t5, 4
    addi    t2, t2, 4
    j       1b
2:
    li      a0, 256
    sub     a0, a0, t5
    ret

plasma_sched_get_current:
    la      t0, g_current_tcb
    lw      a0, 0(t0)
    ret

plasma_sched_get_ticks:
    la      t0, g_tick_lo
    lw      a0, 0(t0)
    la      t1, g_tick_hi
    lw      a1, 0(t1)
    ret

plasma_sched_get_bitmap:
    la      t0, g_ready_bitmap
    lw      a0, 0(t0)
    ret

plasma_sched_get_idle_tcb:
    la      t0, g_idle_tcb
    lw      a0, 0(t0)
    ret

plasma_sched_get_ctx_switches:
    la      t0, g_ctx_switches
    lw      a0, 0(t0)
    ret

plasma_sched_get_idle_entries:
    la      t0, g_idle_entries
    lw      a0, 0(t0)
    ret

plasma_idle_task_entry:
1:
    la      t0, g_idle_entries
    lw      t1, 0(t0)
    addi    t1, t1, 1
    sw      t1, 0(t0)
    wfi
    j       1b

plasma_task_return_trampoline:
    syscall 7
    j       plasma_task_return_trampoline
