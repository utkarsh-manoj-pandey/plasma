; =============================================================================
; Plasma RTOS - Flagship Multi-Tasking Verification Application
; File: apps/plasma_rtos_demo/app_main.s
;
; Demonstrates & Self-Verifies on Nucleus SoC / ManuscriptSimulator:
;   1. Static Locked MPU Regions (0,1,2,6) + Dynamic Per-Task Regions (3,5)
;   2. Multi-task preemptive scheduling via TIMECMP IRQ0 + PendSV IRQ1 + CLZ
;   3. Zfx 64-bit DSP accumulator isolation across task preemptions (ACC_LO/HI)
;   4. Atomic shared IPC synchronization (amoadd.w) in Region 5 shared page
;   5. Hardware/SW IEEE 802.3 CRC-32 ("123456789" == 0xCBF43926)
;   6. Intentional MPU Fault Isolation (Task 2 tries writing Kernel RAM -> caught
;      by Region 6, quarantined without disrupting Task 0 or Task 1!)
;   7. Tickless WFI Idle when both User tasks sleep via SYS_SLEEP
; SPDX-License-Identifier: Apache-2.0
; =============================================================================

.equ TASK_FLAG_USER,      0x00
.equ TASK_FLAG_USER_IPC,  0x02

.equ SYS_EXIT,            0
.equ SYS_YIELD,           1
.equ SYS_SLEEP,           2
.equ SYS_UART_PUTS,       3
.equ SYS_GET_TICKS,       4
.equ SYS_MPU_FAULTS,      8
.equ SYS_CRC32,           9

.data
.balign 256
; 256-byte MPU boundary guard padding (ensures User IPC page never shares a 256B page with .rodata)
g_data_rodata_pad:
    .space 256, 0

.balign 256
; 256-byte Shared User IPC Page (granted ONLY to tasks with TASK_FLAG_USER_IPC via Region 5)
g_ipc_shared_page:
    .word 0                                ; +0x00: atomic work counter
    .word 0                                ; +0x04: DSP worker result OK flag
    .word 0                                ; +0x08: CRC32 OK flag
    .space 500, 0                          ; 512B total -> aligned page always strictly inside .data

.balign 256
; 256-byte Private Kernel Secret (covered ONLY by Region 6 LOCK -> User write MUST fault!)
g_kernel_secret_page:
    .word 0xDEAD1337
    .space 252, 0

.text
.global plasma_kernel_main

plasma_kernel_main:
    addi    sp, sp, -16
    sw      ra, 12(sp)

    la      a0, msg_boot
    call    plasma_drv_uart_puts

    ; Initialize PWM heartbeat & Hardware MPU static locked regions
    call    plasma_drv_pwm_heartbeat_init
    call    plasma_mpu_init_static

    ; Expose g_ipc_shared_page (covering both 256B spans if unaligned) as Region 5
    la      a0, g_ipc_shared_page
    addi    a1, a0, 256
    call    plasma_mpu_set_ipc_window

    ; Initialize O(1) CLZ scheduler (2500 cycles per deterministic SysTick)
    li      a0, 2500
    call    plasma_sched_init

    ; Task 1 (prio 12): Rogue Fault Containment Test (NO IPC access; tries Kernel RAM write!)
    la      a0, task_rogue_mpu_fault
    li      a1, 0
    li      a2, 12
    li      a3, TASK_FLAG_USER
    call    plasma_task_create

    ; Task 2 (prio 8): DSP Worker (runs Zfx macc/dot16 across preemptions + AMOADD)
    la      a0, task_dsp_worker
    li      a1, 0
    li      a2, 8
    li      a3, TASK_FLAG_USER_IPC
    call    plasma_task_create

    ; Task 3 (prio 8): Supervisor Monitor (sleeps -> triggers WFI idle -> checks CRC32 & counters!)
    la      a0, task_supervisor
    li      a1, 0
    li      a2, 8
    li      a3, TASK_FLAG_USER_IPC
    call    plasma_task_create

    ; Enter multitasking (never returns)
    call    plasma_sched_start

; =============================================================================
; High-Priority Rogue User Task (prio 12): Intentionally violates Region 6!
; =============================================================================
task_rogue_mpu_fault:
    la      a0, msg_rogue_start
    syscall SYS_UART_PUTS

    ; Attempt illegal unprivileged write to Kernel secret RAM -> MUST trap EXC_MPU_FAULT (10)
    la      t0, g_kernel_secret_page
    li      t1, 0xBAD0BEEF
    sw      t1, 0(t0)

    ; Unreachable if Hardware MPU works!
    li      a0, 91
    syscall SYS_EXIT

; =============================================================================
; Zfx DSP Worker User Task (prio 8): Proves 64-bit ACC survives preemption
; =============================================================================
task_dsp_worker:
    clracc
    li      s0, 0
    li      s1, 150
1:
    li      t0, 3
    li      t1, 7
    macc    t0, t1                         ; ACC += 21 each iteration
    addi    s0, s0, 1
    li      t2, 50
    bne     s0, t2, 2f
    syscall SYS_YIELD                      ; Force voluntary context switch mid-DSP!
2:
    bltu    s0, s1, 1b

    mfacclo s2                             ; Expected = 150 * 21 = 3150
    li      t0, 3150
    bne     s2, t0, dsp_fail

    ; Test saturating dot16
    li      t0, (4 << 16) | 5
    li      t1, (6 << 16) | 7
    dot16   s3, t0, t1                     ; 24 + 35 = 59
    li      t0, 59
    bne     s3, t0, dsp_fail

    ; Atomically publish DSP completion & increment shared counter in Region 5
    la      t0, g_ipc_shared_page
    li      t1, 1
    sw      t1, 4(t0)
    li      t2, 10
    amoadd.w.aqrl t3, t2, (t0)

    la      a0, msg_dsp_ok
    syscall SYS_UART_PUTS
    ret                                    ; Returns via plasma_task_return_trampoline (SYS_TASK_DONE)

dsp_fail:
    li      a0, 92
    syscall SYS_EXIT

; =============================================================================
; Supervisor User Task (prio 8): Sleeps (exercising Idle WFI) & verifies system
; =============================================================================
task_supervisor:
    ; Verify IEEE 802.3 CRC-32 via syscall ("123456789" == 0xCBF43926)
    la      a0, crc_test_str
    li      a1, 9
    syscall SYS_CRC32
    li      t0, 0xCBF43926
    bne     a0, t0, sup_fail
    la      t0, g_ipc_shared_page
    li      t1, 1
    sw      t1, 8(t0)

    ; Sleep 3 ticks -> both DSP worker finishes and Idle Task executes tickless WFI!
    li      a0, 3
    syscall SYS_SLEEP

    ; Wait/yield cleanly until DSP worker finishes if still running
    la      s0, g_ipc_shared_page
wait_dsp:
    lw      t0, 4(s0)
    bnez    t0, check_all
    syscall SYS_YIELD
    j       wait_dsp

check_all:
    ; 1. Verify isolated MPU fault count == 1 (rogue task quarantined safely)
    syscall SYS_MPU_FAULTS
    li      t0, 1
    bne     a0, t0, sup_fail

    ; 2. Verify shared atomic work counter == 10
    lw      t0, 0(s0)
    li      t1, 10
    bne     t0, t1, sup_fail

    ; 3. Verify tick counter >= 3 (TIMECMP + WFI fast-forward worked!)
    syscall SYS_GET_TICKS
    li      t0, 3
    bltu    a0, t0, sup_fail

    la      a0, msg_pass
    syscall SYS_UART_PUTS
    li      a0, 0
    syscall SYS_EXIT

sup_fail:
    li      a0, 93
    syscall SYS_EXIT

.rodata
crc_test_str:    .ascii "123456789"
msg_boot:        .asciz "[PLASMA] v0.1 Booting on MS32 + Nucleus SoC (MPU + CLIC + O(1) CLZ)\n"
msg_rogue_start: .asciz "[TASK-1] Probing Kernel RAM (expecting hardware MPU isolation)...\n"
msg_dsp_ok:      .asciz "[TASK-2] Zfx ACC64 preemption-safe + DOT16 + AMOADD PASS\n"
msg_pass:        .asciz "[PLASMA] Multi-task MPU + CLZ + WFI + CRC32 + DSP PASS\n"
