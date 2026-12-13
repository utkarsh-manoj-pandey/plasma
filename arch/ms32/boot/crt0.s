; =============================================================================
; Plasma RTOS - Cold Boot Startup & Mode-1 CLIC Vector Table (arch/ms32/boot/crt0.s)
; Compatible with Manuscript-32 (MS32 v1.0) & Nucleus CPU SoC (BOOT_ROM or ITCM)
; SPDX-License-Identifier: Apache-2.0
; =============================================================================

.equ PSW_BOOT_KERN,          0x00000011    ; PRIV=1 | AUTO_SP=1 | IE=0
.equ UART0_BAUD_DIV,         0xF000000C
.equ SYSCTRL_CLK_HZ,         0xF000F004
.equ SYSCTRL_CAPABILITY,     0xF000F010
.equ SIM_EXIT_ADDR,          0xF0000FFC
.equ DEFAULT_BAUD,           115200
.equ NUCLEUS_CAP_MAGIC,      0x4E31        ; "N1" in SOC_CAPABILITY[31:16]
.equ ITCM_BASE_ADDR,         0x10000000

; CLIC Priority Packing (4 bits per IRQ, higher wins; IRQ_SW=1 lowest so PendSV runs last)
; IRQ0(SysTick)=4, IRQ1(SW/PendSV)=1, IRQ2(UART0)=5, IRQ3(GPIO)=6,
; IRQ4(SPI0)=6, IRQ5(I2C0)=6, IRQ6(DMA0)=7, IRQ7(HIL_LINK)=8
.equ CLIC_PRIO0_INIT,        0x87666514
; IRQ8(WDT_PREWARN)=15 (highest safety), IRQ9(PWM)=5, IRQ10..15=1
.equ CLIC_PRIO1_INIT,        0x1111115F

.vectors
.balign 256
.global _start
.global plasma_vector_table

; 256-byte Mode-1 CLIC Jump-Slot Vector Table (64 x 4-byte aligned slots)
; Kept strictly inside its own 256 B page so .text starts cleanly on a 256 B MPU boundary.
plasma_vector_table:
    j       plasma_sync_trap_entry         ; Slot 0 (0x00): Synchronous Exceptions
    nop                                    ; Slot 1
    nop                                    ; Slot 2
    nop                                    ; Slot 3
    nop                                    ; Slot 4
    nop                                    ; Slot 5
    nop                                    ; Slot 6
    nop                                    ; Slot 7
    nop                                    ; Slot 8
    nop                                    ; Slot 9
    nop                                    ; Slot 10
    nop                                    ; Slot 11
    nop                                    ; Slot 12
    nop                                    ; Slot 13
    nop                                    ; Slot 14
    nop                                    ; Slot 15
    j       plasma_irq_common              ; Slot 16 (0x40): IRQ0  TIMECMP SysTick
    j       plasma_irq_common              ; Slot 17 (0x44): IRQ1  IRQ_SW (PendSV)
    j       plasma_irq_common              ; Slot 18 (0x48): IRQ2  UART0
    j       plasma_irq_common              ; Slot 19 (0x4C): IRQ3  GPIO
    j       plasma_irq_common              ; Slot 20 (0x50): IRQ4  SPI0 / XIP
    j       plasma_irq_common              ; Slot 21 (0x54): IRQ5  I2C0
    j       plasma_irq_common              ; Slot 22 (0x58): IRQ6  DMA0
    j       plasma_irq_common              ; Slot 23 (0x5C): IRQ7  PMOD HIL_LINK
    j       plasma_irq_common              ; Slot 24 (0x60): IRQ8  WDT Pre-Warn
    j       plasma_irq_common              ; Slot 25 (0x64): IRQ9  TIMER_PWM
    j       plasma_irq_common              ; Slot 26 (0x68): IRQ10 External
    j       plasma_irq_common              ; Slot 27 (0x6C): IRQ11 External
    j       plasma_irq_common              ; Slot 28 (0x70): IRQ12 External
    j       plasma_irq_common              ; Slot 29 (0x74): IRQ13 External
    j       plasma_irq_common              ; Slot 30 (0x78): IRQ14 External
    j       plasma_irq_common              ; Slot 31 (0x7C): IRQ15 External
    .space  32 * 4, 0                      ; Pad vector table to exact 256 bytes (0x100)

.text
.balign 256
_start:
    la      gp, __global_pointer$
    la      sp, __kernel_stack_top
    srli    sp, sp, 4
    slli    sp, sp, 4

    ; Auto-discover actual Nucleus TCM size from SYSCTRL.SOC_CAPABILITY if present
    li      t0, SYSCTRL_CAPABILITY
    lw      t1, 0(t0)
    srli    t2, t1, 16
    li      t3, NUCLEUS_CAP_MAGIC
    bne     t2, t3, 1f
    andi    t2, t1, 0x3F                   ; TCM_KB / 4
    beqz    t2, 1f
    slli    t2, t2, 12                     ; * 4096 bytes
    li      t3, ITCM_BASE_ADDR
    add     t2, t3, t2                     ; Hardware TCM ceiling
    bgeu    t2, sp, 1f
    mv      sp, t2                         ; Clamp stack safely to 64 KB if smaller FPGA
    srli    sp, sp, 4
    slli    sp, sp, 4
1:
    csrw    ksp, sp

    ; Install CLIC Mode-1 Jump-Slot Vector Table (bit 0 = 1)
    la      t0, plasma_vector_table
    ori     t0, t0, 1
    csrw    vtbase, t0

    ; Enforce Kernel mode + AUTO_SP_SWAP with interrupts masked during early init
    li      t0, PSW_BOOT_KERN
    csrw    psw, t0

    ; Zero-initialize .bss [__bss_start .. __bss_end)
    la      t0, __bss_start
    la      t1, __bss_end
2:
    bgeu    t0, t1, 3f
    sw      zero, 0(t0)
    addi    t0, t0, 4
    j       2b
3:
    ; Dynamically calibrate UART0 BAUD_DIV = SYSCTRL.CLK_FREQ_HZ / 115200
    li      t0, SYSCTRL_CLK_HZ
    lw      t1, 0(t0)
    beqz    t1, 4f
    li      t2, DEFAULT_BAUD
    divu    t3, t1, t2
    bnez    t3, 5f
    li      t3, 1
5:
    li      t0, UART0_BAUD_DIV
    sw      t3, 0(t0)
4:
    ; Program deterministic CLIC interrupt priorities
    li      t0, CLIC_PRIO0_INIT
    csrw    irq_prio0, t0
    li      t0, CLIC_PRIO1_INIT
    csrw    irq_prio1, t0

    fence   iorw, iorw
    fence.i

    csrr    a0, hart_id
    call    plasma_kernel_main

    ; Deterministic halt if kernel returns
    li      t0, SIM_EXIT_ADDR
    sw      a0, 0(t0)
    halt
