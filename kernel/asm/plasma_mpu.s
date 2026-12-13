; =============================================================================
; Plasma RTOS - Hardware MPU 8-Region Isolation & Fault Containment
; File: kernel/asm/plasma_mpu.s
;
; Priority Hierarchy (Lowest index wins in ms32_mpu.sv & ManuscriptSimulator):
;   Region 0 [LOCK]: 0x0000_0000 .. 0x0000_00FF  Kernel Null Guard (R only, no USER)
;   Region 1 [LOCK]: [__text_start .. __rodata_end - 256] Shared Code/Rodata (USER R|X)
;   Region 2 [LOCK]: 0xF000_0000 .. 0xFFFF_FF00  Kernel-only MMIO Window (R|W, no USER)
;   Region 3 [DYN ]: Per-Task Private User Stack (USER R|W, 256B page)
;   Region 4 [DYN ]: Per-Task Private Scratch Data (USER R|W or 0)
;   Region 5 [DYN ]: Optional Task Shared IPC / Mailbox Window (USER R|W or 0)
;   Region 6 [LOCK]: [__data_start .. __bss_end - 256] Kernel RAM + Stack Guard Pages (R|W, no USER)
;   Region 7 [DYN ]: Optional User External SDRAM / Expansion Grant (0 if disabled)
; SPDX-License-Identifier: Apache-2.0
; =============================================================================

.equ MPU_KERN_RO_LOCK,   0x43              ; EN | R | LOCK (no W, no X, no USER)
.equ MPU_USER_RX_LOCK,   0x5B              ; EN | R | X | USER | LOCK
.equ MPU_KERN_RW_LOCK,   0x47              ; EN | R | W | LOCK (no USER)
.equ MPU_USER_RW,        0x17              ; EN | R | W | USER (dynamic)
.equ MMIO_BASE_PAGE,     0xF0000000
.equ MMIO_LIMIT_PAGE,    0xFFFFFF00

; TCB offsets matching kernel/asm/plasma_sched.s
.equ TCB_MPU_BASE3,      24
.equ TCB_MPU_LIMIT3,     28
.equ TCB_MPU_BASE4,      32
.equ TCB_MPU_LIMIT4,     36
.equ TCB_FLAGS,          60
.equ TASK_FLAG_ALLOW_IPC, 0x02             ; bit 1 grants Region 5 shared IPC window

.equ MMIO_SYSCTRL_SCRATCH, 0xF000F018
.equ BLACKBOX_TAG_HI,     0xB0000000

.bss
.balign 4
g_mpu_fault_count:  .word 0
g_mpu_last_tval:    .word 0
g_mpu_last_cfg:     .word 0
g_mpu_ipc_base5:    .word 0
g_mpu_ipc_limit5:   .word 0

.text
.global plasma_mpu_init_static
.global plasma_mpu_set_ipc_window
.global plasma_mpu_switch_task
.global plasma_mpu_handle_fault
.global plasma_mpu_get_fault_count

; =============================================================================
; Configure and LOCK static kernel/shared MPU Regions 0, 1, 2, 6
; =============================================================================
plasma_mpu_init_static:
    ; Region 0: Null Pointer & ROM Trap Vector Guard [0x0000_0000 .. 0x0000_00FF]
    li      t0, 0x00000000
    csrw    mpu_limit0, t0
    li      t0, MPU_KERN_RO_LOCK
    csrw    mpu_base0, t0

    ; Region 1: Shared Executable .text + .rodata [__text_start .. __rodata_end_aligned]
    la      t0, __text_start
    srli    t0, t0, 8
    slli    t0, t0, 8
    la      t1, __rodata_end
    addi    t1, t1, 255
    srli    t1, t1, 8
    slli    t1, t1, 8
    addi    t1, t1, -256                   ; Inclusive end 256B page
    bgeu    t1, t0, 1f
    mv      t1, t0
1:
    csrw    mpu_limit1, t1
    ori     t0, t0, MPU_USER_RX_LOCK
    csrw    mpu_base1, t0

    ; Region 2: Kernel-only SoC MMIO [0xF000_0000 .. 0xFFFF_FFFF]
    li      t0, MMIO_LIMIT_PAGE
    csrw    mpu_limit2, t0
    li      t0, MMIO_BASE_PAGE | MPU_KERN_RW_LOCK
    csrw    mpu_base2, t0

    ; Region 6: Kernel private RAM + Stack Guard Pages [__data_start .. __bss_end_aligned]
    la      t0, __data_start
    srli    t0, t0, 8
    slli    t0, t0, 8
    la      t1, __bss_end
    addi    t1, t1, 255
    srli    t1, t1, 8
    slli    t1, t1, 8
    addi    t1, t1, -256
    bgeu    t1, t0, 2f
    mv      t1, t0
2:
    csrw    mpu_limit6, t1
    ori     t0, t0, MPU_KERN_RW_LOCK
    csrw    mpu_base6, t0

    ; Clear dynamic regions 3, 4, 5, 7 initially
    csrw    mpu_base3, zero
    csrw    mpu_limit3, zero
    csrw    mpu_base4, zero
    csrw    mpu_limit4, zero
    csrw    mpu_base5, zero
    csrw    mpu_limit5, zero
    csrw    mpu_base7, zero
    csrw    mpu_limit7, zero

    la      t0, g_mpu_ipc_base5
    sw      zero, 0(t0)
    la      t0, g_mpu_ipc_limit5
    sw      zero, 0(t0)

    mpu.inv
    ret

; =============================================================================
; Configure optional Shared User IPC Page (Region 5)
; a0 = base_addr (256B aligned), a1 = end_page_addr (inclusive 256B aligned)
; =============================================================================
plasma_mpu_set_ipc_window:
    srli    t0, a0, 8
    slli    t0, t0, 8
    ori     t0, t0, MPU_USER_RW
    srli    t1, a1, 8
    slli    t1, t1, 8
    la      t2, g_mpu_ipc_base5
    sw      t0, 0(t2)
    la      t2, g_mpu_ipc_limit5
    sw      t1, 0(t2)
    ret

; =============================================================================
; Switch dynamic per-task MPU Regions 3, 4, 5 for incoming TCB (a0 = tcb)
; =============================================================================
plasma_mpu_switch_task:
    lw      t0, TCB_MPU_LIMIT3(a0)
    lw      t1, TCB_MPU_BASE3(a0)
    csrw    mpu_limit3, t0
    csrw    mpu_base3, t1

    lw      t0, TCB_MPU_LIMIT4(a0)
    lw      t1, TCB_MPU_BASE4(a0)
    csrw    mpu_limit4, t0
    csrw    mpu_base4, t1

    ; Enable Region 5 shared IPC grant ONLY if TASK_FLAG_ALLOW_IPC is set
    lw      t2, TCB_FLAGS(a0)
    andi    t2, t2, TASK_FLAG_ALLOW_IPC
    beqz    t2, clear_ipc_reg
    la      t3, g_mpu_ipc_limit5
    lw      t0, 0(t3)
    la      t3, g_mpu_ipc_base5
    lw      t1, 0(t3)
    csrw    mpu_limit5, t0
    csrw    mpu_base5, t1
    j       done_mpu_sw
clear_ipc_reg:
    csrw    mpu_base5, zero
    csrw    mpu_limit5, zero
done_mpu_sw:
    mpu.inv
    ret

; =============================================================================
; Handle EXC_MPU_FAULT (cause = 10): Record telemetry, quarantine/kill faulted task
; a0 = faulting_addr (etval), a1 = frame_sp
; Returns a0 = next_frame_sp to resume
; =============================================================================
plasma_mpu_handle_fault:
    addi    sp, sp, -16
    sw      ra, 12(sp)
    sw      s0, 8(sp)
    sw      s1, 4(sp)
    mv      s0, a0                         ; fault addr
    mv      s1, a1                         ; frame_sp

    la      t0, g_mpu_last_tval
    sw      s0, 0(t0)
    csrr    t1, mpu_cfg
    la      t0, g_mpu_last_cfg
    sw      t1, 0(t0)

    la      t0, g_mpu_fault_count
    lw      t2, 0(t0)
    addi    t2, t2, 1
    sw      t2, 0(t0)

    call    plasma_sched_get_current
    lw      t3, 56(a0)                     ; tcb->task_id
    slli    t3, t3, 8
    ori     t3, t3, 10                     ; EXC_MPU_FAULT=10
    li      t4, BLACKBOX_TAG_HI
    or      t3, t3, t4
    li      t4, MMIO_SYSCTRL_SCRATCH
    sw      t3, 0(t4)

    la      a0, msg_mpu_hdr
    call    plasma_drv_uart_puts
    call    plasma_sched_get_current
    lw      a0, 56(a0)                     ; tcb->task_id
    call    plasma_drv_uart_puthex32
    la      a0, msg_mpu_addr
    call    plasma_drv_uart_puts
    mv      a0, s0
    call    plasma_drv_uart_puthex32
    la      a0, msg_mpu_nl
    call    plasma_drv_uart_puts

    mv      a0, s1
    call    plasma_sched_fault_handle

    lw      s1, 4(sp)
    lw      s0, 8(sp)
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

plasma_mpu_get_fault_count:
    la      t0, g_mpu_fault_count
    lw      a0, 0(t0)
    ret

.rodata
msg_mpu_hdr:  .asciz "[PLASMA-MPU] Fault isolated! Task="
msg_mpu_addr: .asciz " Addr="
msg_mpu_nl:   .asciz " -> Task Quarantined\n"
