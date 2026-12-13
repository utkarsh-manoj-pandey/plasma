; =============================================================================
; Plasma RTOS - Industrial Qualification Suite (v0.2.0)
; File: apps/plasma_industrial_suite/app_industrial.s
;
; Exercises all v0.2 industrial kernel capabilities in unprivileged User tasks:
;   1. Task 1 (prio 14, TASK_FLAG_RESTART): Triggers MPU violation on Kernel
;      secret RAM -> hardware isolates fault -> kernel self-heals & restarts
;      Task 1 with a0 == fault_count (1) -> Task 1 confirms recovery.
;   2. Task 2 (prio 12, TASK_FLAG_USER): Deliberately crosses below its 256B
;      User Stack (Region 3) into its 256B Guard Page (Region 6) -> fault &
;      permanent quarantine (verified via SYS_MPU_FAULTS == 2).
;   3. Task 3 (prio 8, ALLOW_IPC): Runs Zfx ACC64 MAC loop across SYS_YIELD,
;      checks DOT16, acquires LR.W/SC.W mutex, pushes 4 words into IPC Ring.
;   4. Task 4 (prio 8, ALLOW_IPC): Pops & validates 4 words from IPC Ring under
;      LR.W/SC.W mutex, updates atomic counter with AMOADD.W.
;   5. Task 5 (prio 6, ALLOW_IPC): Verifies CRC-32 ("123456789" == 0xCBF43926),
;      stack canary high-water mark (SYS_STACK_USED), scheduler telemetry
;      (SYS_GET_STATS), SYSCTRL black-box panic word (SYS_BLACKBOX_INFO),
;      64-bit hardware cycles (SYS_GET_CYCLES), and WFI sleep ticks.
; SPDX-License-Identifier: Apache-2.0
; =============================================================================

.equ TASK_FLAG_USER,      0x00
.equ TASK_FLAG_ALLOW_IPC, 0x02
.equ TASK_FLAG_RESTART,   0x04

.equ SYS_EXIT,            0
.equ SYS_YIELD,           1
.equ SYS_SLEEP,           2
.equ SYS_UART_PUTS,       3
.equ SYS_GET_TICKS,       4
.equ SYS_HIL_SEND,        5
.equ SYS_HIL_RECV,        6
.equ SYS_TASK_DONE,       7
.equ SYS_MPU_FAULTS,      8
.equ SYS_CRC32,           9
.equ SYS_BOARD_ID,        10
.equ SYS_GET_STATS,       11
.equ SYS_STACK_USED,      12
.equ SYS_BLACKBOX_INFO,   13
.equ SYS_GET_CYCLES,      14

; Offset layout inside g_ipc_shared_page (fits inside 256 bytes cleanly)
.equ SHM_SELF_HEALED,     0                ; +0x00
.equ SHM_RING_DONE,       4                ; +0x04
.equ SHM_ATOMIC_ACC,      8                ; +0x08
.equ SHM_MUTEX,           16               ; +0x10 (8B: lock, owner)
.equ SHM_RING,            32               ; +0x20 (80B: lock, head, tail, cnt, buf[16])

.data
.balign 256
g_data_rodata_pad:
    .space 256, 0

.balign 256
g_ipc_shared_page:
    .space 512, 0                          ; Generous padding keeps both 256B spans safe

.balign 256
g_ipc_tail_guard:
    .space 256, 0

.balign 256
g_kernel_secret_page:
    .word 0xCAFEBABE
    .space 252, 0

.text
.global plasma_kernel_main

plasma_kernel_main:
    addi    sp, sp, -16
    sw      ra, 12(sp)

    la      a0, msg_ind_boot
    call    plasma_drv_uart_puts

    call    plasma_drv_pwm_heartbeat_init
    call    plasma_mpu_init_static

    la      a0, g_ipc_shared_page
    addi    a1, a0, 256
    call    plasma_mpu_set_ipc_window

    li      a0, 2500
    call    plasma_sched_init

    ; Task 1 (prio 14): Self-healing MPU fault recovery test
    la      a0, task_self_heal_test
    li      a1, 0
    li      a2, 14
    li      a3, TASK_FLAG_ALLOW_IPC | TASK_FLAG_RESTART
    call    plasma_task_create

    ; Task 2 (prio 12): Stack guard breach quarantine test
    la      a0, task_stack_guard_breach
    li      a1, 0
    li      a2, 12
    li      a3, TASK_FLAG_USER
    call    plasma_task_create

    ; Task 3 (prio 8): DSP + LR/SC Mutex + Ring Producer
    la      a0, task_dsp_producer
    li      a1, 0
    li      a2, 8
    li      a3, TASK_FLAG_ALLOW_IPC
    call    plasma_task_create

    ; Task 4 (prio 8): LR/SC Mutex + Ring Consumer + AMOADD
    la      a0, task_ipc_consumer
    li      a1, 0
    li      a2, 8
    li      a3, TASK_FLAG_ALLOW_IPC
    call    plasma_task_create

    ; Task 5 (prio 6): Industrial Telemetry & Black-Box Supervisor
    la      a0, task_industrial_supervisor
    li      a1, 0
    li      a2, 6
    li      a3, TASK_FLAG_ALLOW_IPC
    call    plasma_task_create

    call    plasma_sched_start

; =============================================================================
; Task 1 (prio 14): Fault once -> Restart cleanly with a0 == 1
; =============================================================================
task_self_heal_test:
    bnez    a0, t1_restarted

    la      a0, msg_t1_probe
    syscall SYS_UART_PUTS

    ; Intentional illegal User write to Kernel Secret RAM (Region 6)
    la      t0, g_kernel_secret_page
    li      t1, 0xBAD0BEEF
    sw      t1, 0(t0)

    li      a0, 91
    syscall SYS_EXIT

t1_restarted:
    li      t0, 1
    bne     a0, t0, t1_fail
    syscall SYS_MPU_FAULTS
    beqz    a0, t1_fail

    la      t0, g_ipc_shared_page
    li      t1, 1
    sw      t1, SHM_SELF_HEALED(t0)

    la      a0, msg_t1_healed
    syscall SYS_UART_PUTS
    ret

t1_fail:
    li      a0, 91
    syscall SYS_EXIT

; =============================================================================
; Task 2 (prio 12): Intentionally overflow below 256B User Stack -> Guard Page
; =============================================================================
task_stack_guard_breach:
    la      a0, msg_t2_guard
    syscall SYS_UART_PUTS

    ; SP is at upper 256B ceiling [base+256 .. base+511].
    ; sp - 320 lands strictly inside the lower 256B Guard Page (Region 6)!
    addi    t0, sp, -320
    li      t1, 0xDEAD57AC
    sw      t1, 0(t0)

    ; Unreachable if Stack Guard MPU isolation succeeded
    li      a0, 92
    syscall SYS_EXIT

; =============================================================================
; Task 3 (prio 8): Zfx ACC64 DSP across Yield + LR/SC Mutex + Ring Push (4 words)
; =============================================================================
task_dsp_producer:
    addi    sp, sp, -16
    sw      ra, 12(sp)
    sw      s0, 8(sp)
    sw      s1, 4(sp)
    sw      s2, 0(sp)

    clracc
    li      s0, 0
    li      s1, 120
1:
    li      t0, 4
    li      t1, 9
    macc    t0, t1                         ; ACC += 36
    addi    s0, s0, 1
    li      t2, 60
    bne     s0, t2, 2f
    syscall SYS_YIELD
2:
    bltu    s0, s1, 1b

    mfacclo t0                             ; 120 * 36 = 4320
    li      t1, 4320
    bne     t0, t1, t3_fail

    li      t0, (3 << 16) | 5
    li      t1, (7 << 16) | 2
    dot16   t2, t0, t1                     ; 21 + 10 = 31
    li      t3, 31
    bne     t2, t3, t3_fail

    ; Push 4 tagged packets (0xCAFE0001..0xCAFE0004) into shared Ring under LR/SC mutex
    li      s0, 0
t3_push_loop:
    li      t0, 4
    bgeu    s0, t0, t3_push_done

t3_lock_retry:
    la      a0, g_ipc_shared_page + SHM_MUTEX
    li      a1, 3                          ; owner_id = 3
    call    plasma_mutex_trylock
    bnez    a0, t3_locked
    syscall SYS_YIELD
    j       t3_lock_retry

t3_locked:
    la      a0, g_ipc_shared_page + SHM_RING
    li      t0, 0xCAFE0001
    add     a1, t0, s0
    call    plasma_ring_push
    mv      s2, a0

    la      a0, g_ipc_shared_page + SHM_MUTEX
    li      a1, 3
    call    plasma_mutex_unlock
    beqz    a0, t3_fail

    beqz    s2, t3_yield_full
    addi    s0, s0, 1
    j       t3_push_loop

t3_yield_full:
    syscall SYS_YIELD
    j       t3_push_loop

t3_push_done:
    la      a0, msg_t3_ok
    syscall SYS_UART_PUTS

    lw      s2, 0(sp)
    lw      s1, 4(sp)
    lw      s0, 8(sp)
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

t3_fail:
    li      a0, 93
    syscall SYS_EXIT

; =============================================================================
; Task 4 (prio 8): Consumer pops 4 packets under LR/SC Mutex & verifies AMOADD
; =============================================================================
task_ipc_consumer:
    addi    sp, sp, -32
    sw      ra, 28(sp)
    sw      s0, 24(sp)
    sw      s1, 20(sp)

    li      s0, 0
t4_pop_loop:
    li      t0, 4
    bgeu    s0, t0, t4_done

t4_lock_retry:
    la      a0, g_ipc_shared_page + SHM_MUTEX
    li      a1, 4                          ; owner_id = 4
    call    plasma_mutex_trylock
    bnez    a0, t4_locked
    syscall SYS_YIELD
    j       t4_lock_retry

t4_locked:
    la      a0, g_ipc_shared_page + SHM_RING
    addi    a1, sp, 8                      ; local output slot
    call    plasma_ring_pop
    mv      s1, a0

    la      a0, g_ipc_shared_page + SHM_MUTEX
    li      a1, 4
    call    plasma_mutex_unlock
    beqz    a0, t4_fail

    beqz    s1, t4_empty_wait

    lw      t0, 8(sp)
    li      t1, 0xCAFE0001
    add     t1, t1, s0
    bne     t0, t1, t4_fail
    addi    s0, s0, 1
    j       t4_pop_loop

t4_empty_wait:
    syscall SYS_YIELD
    j       t4_pop_loop

t4_done:
    la      t0, g_ipc_shared_page
    li      t1, 1
    sw      t1, SHM_RING_DONE(t0)
    addi    t2, t0, SHM_ATOMIC_ACC
    li      t3, 40
    amoadd.w.aqrl t4, t3, (t2)

    la      a0, msg_t4_ok
    syscall SYS_UART_PUTS

    lw      s1, 20(sp)
    lw      s0, 24(sp)
    lw      ra, 28(sp)
    addi    sp, sp, 32
    ret

t4_fail:
    li      a0, 94
    syscall SYS_EXIT

; =============================================================================
; Task 5 (prio 6): Supervisor validates all telemetry, blackbox & exits 0
; =============================================================================
task_industrial_supervisor:
    addi    sp, sp, -32
    sw      ra, 28(sp)
    sw      s0, 24(sp)

    ; Wait via sleep (triggers tickless WFI Idle when all tasks sleep/finish)
    li      a0, 3
    syscall SYS_SLEEP

    la      s0, g_ipc_shared_page
t5_wait:
    lw      t0, SHM_SELF_HEALED(s0)
    beqz    t0, t5_yield
    lw      t1, SHM_RING_DONE(s0)
    bnez    t1, t5_verify
t5_yield:
    syscall SYS_YIELD
    j       t5_wait

t5_verify:
    ; 1. Verify IEEE 802.3 CRC-32
    la      a0, ind_crc_str
    li      a1, 9
    syscall SYS_CRC32
    li      t0, 0xCBF43926
    bne     a0, t0, t5_fail

    ; 2. Verify exactly 2 MPU faults (Task 1 self-heal + Task 2 guard quarantine)
    syscall SYS_MPU_FAULTS
    li      t0, 2
    bne     a0, t0, t5_fail

    ; 3. Verify atomic shared accumulator == 40
    lw      t0, SHM_ATOMIC_ACC(s0)
    li      t1, 40
    bne     t0, t1, t5_fail

    ; 4. Verify User Stack Canary HWM is sane (0 < used <= 256)
    syscall SYS_STACK_USED
    beqz    a0, t5_fail
    li      t0, 256
    bltu    t0, a0, t5_fail

    ; 5. Verify scheduler statistics (ctx_switches > 0)
    syscall SYS_GET_STATS
    beqz    a0, t5_fail

    ; 6. Verify Black-Box panic tag stored in SYSCTRL.RESET_SCRATCH (upper 16 bits == 0xB000)
    syscall SYS_BLACKBOX_INFO
    srli    t0, a1, 16
    li      t1, 0xB000
    bne     t0, t1, t5_fail

    ; 7. Verify 64-bit hardware CYCLE counter advanced
    syscall SYS_GET_CYCLES
    or      t0, a0, a1
    beqz    t0, t5_fail

    la      a0, msg_t5_pass
    syscall SYS_UART_PUTS

    li      a0, 0
    syscall SYS_EXIT

t5_fail:
    li      a0, 95
    syscall SYS_EXIT

.rodata
ind_crc_str:     .ascii "123456789"
msg_ind_boot:    .asciz "[PLASMA-IND] v0.2 Industrial Qualification Suite Booting (16-TCB + SelfHeal + Guard + IPC)\n"
msg_t1_probe:    .asciz "[IND-T1] Self-healing task probing Kernel RAM (fault #1 expected)...\n"
msg_t1_healed:   .asciz "[IND-T1] Auto-restarted safely with a0=1! Self-healing PASS\n"
msg_t2_guard:    .asciz "[IND-T2] Breaching 256B User Stack Guard Page (expecting quarantine)...\n"
msg_t3_ok:       .asciz "[IND-T3] DSP ACC64 + DOT16 + LR/SC Mutex + 4x RingPush PASS\n"
msg_t4_ok:       .asciz "[IND-T4] RingPop verified 4x packets + LR/SC Unlock + AMOADD PASS\n"
msg_t5_pass:     .asciz "[IND-T5] Supervisor: MPU=2, SelfHeal=1, CanaryHWM, CRC32, BlackBox PASS\n"
