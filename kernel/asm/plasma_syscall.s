; =============================================================================
; Plasma RTOS - Synchronous Trap, SYSCALL ABI & CLIC IRQ Dispatcher
; File: kernel/asm/plasma_syscall.s
;
; SYSCALL ABI (uimm16 in ETVAL):
;   0 = SYS_EXIT      (a0 = exit_code -> writes SIM_EXIT & halts)
;   1 = SYS_YIELD     (reschedules immediately)
;   2 = SYS_SLEEP     (a0 = ticks -> puts current task to sleep)
;   3 = SYS_UART_PUTS (a0 = pointer to NUL-terminated string)
;   4 = SYS_GET_TICKS (returns 64-bit tick in a0:a1)
;   5 = SYS_HIL_SEND  (a0 = 32-bit word -> writes HIL_LINK TX)
;   6 = SYS_HIL_RECV  (returns a0 = word, a1 = 1 if valid else 0)
;   7 = SYS_TASK_DONE (marks returning task DEAD & switches)
;   8 = SYS_MPU_FAULTS(returns a0 = total isolated MPU fault count)
;   9 = SYS_CRC32     (a0 = buf, a1 = len -> returns IEEE 802.3 CRC-32 in a0)
;  10 = SYS_BOARD_ID  (returns SYSCTRL.BOARD_ID in a0)
; SPDX-License-Identifier: Apache-2.0
; =============================================================================

.equ CTX_EPC,            0
.equ CTX_A0,             44
.equ CTX_A1,             48
.equ CTX_A2,             52

.equ EXC_SYSCALL,        8
.equ EXC_MPU_FAULT,      10

.equ IRQ_TIMER,          0
.equ IRQ_SW,             1
.equ IRQ_UART0,          2
.equ IRQ_GPIO,           3
.equ IRQ_DMA0,           6
.equ IRQ_HIL_LINK,       7
.equ IRQ_WDT,            8
.equ IRQ_PWM,            9

.equ MMIO_SIM_EXIT,      0xF0000FFC
.equ MMIO_SYSCTRL_RST,   0xF000F008
.equ MMIO_SYSCTRL_SCR,   0xF000F018

.text
.global plasma_sync_trap_dispatch
.global plasma_irq_dispatch

; =============================================================================
; Synchronous Trap Dispatcher
; a0 = ecause, a1 = etval, a2 = frame_sp
; Returns a0 = frame_sp to restore
; =============================================================================
plasma_sync_trap_dispatch:
    addi    sp, sp, -16
    sw      ra, 12(sp)
    sw      s0, 8(sp)
    mv      s0, a2                         ; s0 = frame_sp

    li      t0, EXC_SYSCALL
    beq     a0, t0, handle_syscall
    li      t0, EXC_MPU_FAULT
    beq     a0, t0, handle_mpu

    ; Unexpected synchronous exception -> log & halt
    la      a0, msg_unexp_trap
    call    plasma_drv_uart_puts
    csrr    a0, ecause
    call    plasma_drv_uart_puthex32
    la      a0, msg_unexp_epc
    call    plasma_drv_uart_puts
    lw      a0, CTX_EPC(s0)
    call    plasma_drv_uart_puthex32
    la      a0, msg_nl
    call    plasma_drv_uart_puts
    li      a0, 99
    li      t0, MMIO_SIM_EXIT
    sw      a0, 0(t0)
    halt

handle_mpu:
    mv      a0, a1                         ; faulting addr
    mv      a1, s0                         ; frame_sp
    call    plasma_mpu_handle_fault
    j       sync_done

handle_syscall:
    ; Advance return PC past 4-byte SYSCALL instruction first
    lw      t0, CTX_EPC(s0)
    addi    t0, t0, 4
    sw      t0, CTX_EPC(s0)

    ; a1 holds syscall service ID (etval)
    beqz    a1, sys_exit
    li      t0, 1
    beq     a1, t0, sys_yield
    li      t0, 2
    beq     a1, t0, sys_sleep
    li      t0, 3
    beq     a1, t0, sys_uart_puts
    li      t0, 4
    beq     a1, t0, sys_get_ticks
    li      t0, 5
    beq     a1, t0, sys_hil_send
    li      t0, 6
    beq     a1, t0, sys_hil_recv
    li      t0, 7
    beq     a1, t0, sys_task_done
    li      t0, 8
    beq     a1, t0, sys_mpu_faults
    li      t0, 9
    beq     a1, t0, sys_crc32
    li      t0, 10
    beq     a1, t0, sys_board_id
    li      t0, 11
    beq     a1, t0, sys_get_stats
    li      t0, 12
    beq     a1, t0, sys_stack_used
    li      t0, 13
    beq     a1, t0, sys_blackbox_info
    li      t0, 14
    beq     a1, t0, sys_get_cycles

    li      t0, -1
    sw      t0, CTX_A0(s0)
    mv      a0, s0
    j       sync_done

sys_exit:
    lw      a0, CTX_A0(s0)
    li      t0, MMIO_SIM_EXIT
    sw      a0, 0(t0)
    halt

sys_yield:
    mv      a0, s0
    call    plasma_sched_yield_current
    j       sync_done

sys_sleep:
    lw      a1, CTX_A0(s0)                 ; sleep ticks
    mv      a0, s0
    call    plasma_sched_sleep_current
    j       sync_done

sys_uart_puts:
    lw      a0, CTX_A0(s0)
    call    plasma_drv_uart_puts
    mv      a0, s0
    j       sync_done

sys_get_ticks:
    call    plasma_sched_get_ticks
    sw      a0, CTX_A0(s0)
    sw      a1, CTX_A1(s0)
    mv      a0, s0
    j       sync_done

sys_hil_send:
    lw      a0, CTX_A0(s0)
    call    plasma_drv_hil_send
    sw      a0, CTX_A0(s0)
    mv      a0, s0
    j       sync_done

sys_hil_recv:
    call    plasma_drv_hil_pop_rx
    sw      a0, CTX_A0(s0)
    sw      a1, CTX_A1(s0)
    mv      a0, s0
    j       sync_done

sys_task_done:
    mv      a0, s0
    call    plasma_sched_exit_current
    j       sync_done

sys_mpu_faults:
    call    plasma_mpu_get_fault_count
    sw      a0, CTX_A0(s0)
    mv      a0, s0
    j       sync_done

sys_crc32:
    lw      a0, CTX_A0(s0)
    lw      a1, CTX_A1(s0)
    call    plasma_drv_crc32
    sw      a0, CTX_A0(s0)
    mv      a0, s0
    j       sync_done

sys_board_id:
    call    plasma_drv_board_id
    sw      a0, CTX_A0(s0)
    mv      a0, s0
    j       sync_done

sys_get_stats:
    call    plasma_sched_get_ctx_switches
    sw      a0, CTX_A0(s0)
    call    plasma_sched_get_bitmap
    sw      a0, CTX_A1(s0)
    call    plasma_sched_get_idle_entries
    sw      a0, CTX_A2(s0)
    mv      a0, s0
    j       sync_done

sys_stack_used:
    call    plasma_diag_current_ustack_used
    sw      a0, CTX_A0(s0)
    mv      a0, s0
    j       sync_done

sys_blackbox_info:
    li      t0, MMIO_SYSCTRL_RST
    lw      t1, 0(t0)
    sw      t1, CTX_A0(s0)
    li      t0, MMIO_SYSCTRL_SCR
    lw      t1, 0(t0)
    sw      t1, CTX_A1(s0)
    mv      a0, s0
    j       sync_done

sys_get_cycles:
    rdcycleh t1
    rdcycle  t0
    rdcycleh t2
    bne     t1, t2, sys_get_cycles
    sw      t0, CTX_A0(s0)
    sw      t1, CTX_A1(s0)
    mv      a0, s0

sync_done:
    lw      s0, 8(sp)
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

; =============================================================================
; CLIC Interrupt Dispatcher
; a0 = irq_id (from CSR_IRQ_ACK), a1 = frame_sp
; Returns a0 = frame_sp to restore
; =============================================================================
plasma_irq_dispatch:
    addi    sp, sp, -16
    sw      ra, 12(sp)
    sw      s0, 8(sp)
    mv      s0, a1                         ; s0 = frame_sp

    li      t0, -1
    beq     a0, t0, irq_done_same          ; Spurious / already cleared

    li      t0, IRQ_TIMER
    beq     a0, t0, on_irq_timer
    li      t0, IRQ_SW
    beq     a0, t0, on_irq_sw
    li      t0, IRQ_HIL_LINK
    beq     a0, t0, on_irq_hil
    li      t0, IRQ_WDT
    beq     a0, t0, on_irq_wdt
    li      t0, IRQ_GPIO
    beq     a0, t0, on_irq_gpio

irq_done_same:
    mv      a0, s0
    j       irq_exit

on_irq_timer:
    mv      a0, s0
    call    plasma_sched_tick_isr
    j       irq_exit

on_irq_sw:
    mv      a0, s0
    call    plasma_sched_switch_isr
    j       irq_exit

on_irq_hil:
    call    plasma_drv_hil_isr
    mv      a0, s0
    j       irq_exit

on_irq_wdt:
    call    plasma_drv_wdt_prewarn_isr
    mv      a0, s0
    j       irq_exit

on_irq_gpio:
    call    plasma_drv_gpio_clear_irq
    mv      a0, s0

irq_exit:
    lw      s0, 8(sp)
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

.rodata
msg_unexp_trap: .asciz "\n[PLASMA-PANIC] Unexpected Sync Trap ECAUSE="
msg_unexp_epc:  .asciz " EPC="
msg_nl:         .asciz "\n"
