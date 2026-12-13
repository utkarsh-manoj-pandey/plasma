; =============================================================================
; Plasma RTOS - Integrated Nucleus Single-Chip SoC Drivers (Native MS32)
; File: kernel/asm/plasma_drivers.s
;
; Covers:
;   - UART0 (0xF000_0000): polled TX, hex printer, status check
;   - GPIO  (0xF000_1000): dir/out/in + W1C IRQ_PEND clear
;   - WDT   (0xF000_5000): "WDT1" kick + prewarn W1C ISR
;   - PWM   (0xF000_6000): heartbeat PWM init
;   - CRC32 (0xF000_7000): Hardware single-cycle CRC32 if Nucleus N1 detected, else IEEE 802.3 SW CRC32
;   - HIL_LINK (0xF000_8000, IRQ7): Dual-Board PMOD RX ISR -> kernel lock-free ring queue
;   - SYSCTRL  (0xF000_F000): BOARD_ID, CLK_FREQ_HZ, SOC_CAPABILITY
; SPDX-License-Identifier: Apache-2.0
; =============================================================================

.equ MMIO_UART0_TX,          0xF0000000
.equ MMIO_UART0_STATUS,      0xF0000008
.equ MMIO_GPIO_IN,           0xF0001000
.equ MMIO_GPIO_OUT,          0xF0001004
.equ MMIO_GPIO_DIR,          0xF0001008
.equ MMIO_GPIO_IRQ_PEND,     0xF0001010
.equ MMIO_DMA0_SRC,          0xF0004000
.equ MMIO_DMA0_DST,          0xF0004004
.equ MMIO_DMA0_LEN,          0xF0004008
.equ MMIO_DMA0_CTRL,         0xF000400C
.equ MMIO_DMA0_STATUS,       0xF0004010
.equ MMIO_WDT_KEY,           0xF000500C
.equ MMIO_WDT_STATUS,        0xF0005010
.equ MMIO_TIM_CTRL,          0xF0006000
.equ MMIO_TIM_PSC,           0xF0006004
.equ MMIO_TIM_ARR,           0xF000600C
.equ MMIO_TIM_CCR0,          0xF0006014
.equ MMIO_CRC_STATE,         0xF0007000
.equ MMIO_CRC_DATA8,         0xF0007008
.equ MMIO_CRC_RESULT,        0xF000700C
.equ MMIO_RNG_CTRL,          0xF0007010
.equ MMIO_RNG_DATA,          0xF0007014
.equ MMIO_HIL_TX,            0xF0008000
.equ MMIO_HIL_RX,            0xF0008004
.equ MMIO_HIL_STATUS,        0xF0008008
.equ MMIO_HIL_CTRL,          0xF000800C
.equ MMIO_SYSCTRL_BOARD_ID,  0xF000F000
.equ MMIO_SYSCTRL_CAPABILITY,0xF000F010

.equ WDT_KEY_FEED,           0x57445431    ; "WDT1"
.equ CRC32_POLY_REV,         0xEDB88320
.equ NUCLEUS_CAP_MAGIC,      0x4E31

.bss
.balign 4
; 16-entry HIL RX ring queue (80 bytes compatible with plasma_sync.s)
g_hil_rx_queue:   .space 80
g_hil_rx_total:   .word 0
g_wdt_prewarns:   .word 0

.text
.global plasma_drv_uart_putc
.global plasma_drv_uart_puts
.global plasma_drv_uart_puthex32
.global plasma_drv_gpio_clear_irq
.global plasma_drv_pwm_heartbeat_init
.global plasma_drv_wdt_prewarn_isr
.global plasma_drv_crc32
.global plasma_drv_hil_init
.global plasma_drv_hil_send
.global plasma_drv_hil_isr
.global plasma_drv_hil_pop_rx
.global plasma_drv_board_id
.global plasma_drv_wdt_kick
.global plasma_drv_trng_u32
.global plasma_drv_dma_copy32

plasma_drv_uart_putc:
    li      t0, MMIO_UART0_TX
    li      t1, MMIO_UART0_STATUS
1:
    lw      t2, 0(t1)
    andi    t2, t2, 1                      ; TX_READY
    beqz    t2, 1b
    sw      a0, 0(t0)
    ret

plasma_drv_uart_puts:
    addi    sp, sp, -16
    sw      ra, 12(sp)
    sw      s0, 8(sp)
    mv      s0, a0
    beqz    s0, 2f
1:
    lbu     a0, 0(s0)
    beqz    a0, 2f
    call    plasma_drv_uart_putc
    addi    s0, s0, 1
    j       1b
2:
    lw      s0, 8(sp)
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

plasma_drv_uart_puthex32:
    addi    sp, sp, -16
    sw      ra, 12(sp)
    sw      s0, 8(sp)
    sw      s1, 4(sp)
    mv      s0, a0
    li      a0, '0'
    call    plasma_drv_uart_putc
    li      a0, 'x'
    call    plasma_drv_uart_putc
    li      s1, 28
1:
    srl     t0, s0, s1
    andi    t0, t0, 0xF
    li      t1, 10
    bltu    t0, t1, 2f
    addi    a0, t0, 55                     ; 'A' - 10
    j       3f
2:
    addi    a0, t0, 48                     ; '0'
3:
    call    plasma_drv_uart_putc
    addi    s1, s1, -4
    bgez    s1, 1b
    lw      s1, 4(sp)
    lw      s0, 8(sp)
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

plasma_drv_gpio_clear_irq:
    li      t0, MMIO_GPIO_IRQ_PEND
    lw      a0, 0(t0)
    sw      a0, 0(t0)                      ; W1C
    ret

plasma_drv_pwm_heartbeat_init:
    li      t0, MMIO_TIM_CTRL
    sw      zero, 0(t0)
    li      t1, MMIO_TIM_PSC
    li      t2, 999
    sw      t2, 0(t1)
    li      t1, MMIO_TIM_ARR
    li      t2, 1000
    sw      t2, 0(t1)
    li      t1, MMIO_TIM_CCR0
    li      t2, 250
    sw      t2, 0(t1)
    li      t2, 0x13                       ; EN | AUTO_RELOAD | CH0_EN
    sw      t2, 0(t0)
    ret

plasma_drv_wdt_prewarn_isr:
    la      t0, g_wdt_prewarns
    lw      t1, 0(t0)
    addi    t1, t1, 1
    sw      t1, 0(t0)
    li      t0, MMIO_WDT_STATUS
    li      t1, 2                          ; W1C PREWARN_PEND
    sw      t1, 0(t0)
    li      t0, MMIO_WDT_KEY
    li      t1, WDT_KEY_FEED
    sw      t1, 0(t0)
    ret

; uint32_t plasma_drv_crc32(const uint8_t *buf in a0, uint32_t len in a1)
plasma_drv_crc32:
    ; Use Nucleus Hardware CRC-32 engine if SOC_CAPABILITY indicates "N1" & bit[10] CRC
    li      t0, MMIO_SYSCTRL_CAPABILITY
    lw      t1, 0(t0)
    srli    t2, t1, 16
    li      t3, NUCLEUS_CAP_MAGIC
    bne     t2, t3, crc_sw_fallback
    andi    t2, t1, 0x400                  ; bit 10 = CRC_TRNG present
    beqz    t2, crc_sw_fallback

    li      t0, MMIO_CRC_STATE
    li      t1, -1
    sw      t1, 0(t0)
    li      t2, MMIO_CRC_DATA8
1:
    beqz    a1, 2f
    lbu     t3, 0(a0)
    sw      t3, 0(t2)
    addi    a0, a0, 1
    addi    a1, a1, -1
    j       1b
2:
    li      t0, MMIO_CRC_RESULT
    lw      a0, 0(t0)
    ret

crc_sw_fallback:
    li      t0, 0xFFFFFFFF
    li      t1, CRC32_POLY_REV
1:
    beqz    a1, 3f
    lbu     t2, 0(a0)
    xor     t0, t0, t2
    li      t3, 8
2:
    andi    t4, t0, 1
    srli    t0, t0, 1
    beqz    t4, 4f
    xor     t0, t0, t1
4:
    addi    t3, t3, -1
    bnez    t3, 2b
    addi    a0, a0, 1
    addi    a1, a1, -1
    j       1b
3:
    nor     a0, t0, zero
    ret

plasma_drv_hil_init:
    li      t0, MMIO_HIL_STATUS
    li      t1, 0x100                      ; W1C RX_OVERRUN
    sw      t1, 0(t0)
    li      t0, MMIO_HIL_CTRL
    li      t1, 2                          ; RX_IRQ_EN = 1, LOOPBACK = 0
    sw      t1, 0(t0)
    ret

; int plasma_drv_hil_send(uint32_t word in a0) -> 1=sent, 0=busy
plasma_drv_hil_send:
    li      t0, MMIO_HIL_STATUS
    lw      t1, 0(t0)
    andi    t1, t1, 1                      ; TX_READY
    beqz    t1, 1f
    li      t0, MMIO_HIL_TX
    sw      a0, 0(t0)
    li      a0, 1
    ret
1:
    li      a0, 0
    ret

; IRQ7 ISR: Drain HIL_LINK RX FIFO into thread-safe kernel ring queue
plasma_drv_hil_isr:
    addi    sp, sp, -16
    sw      ra, 12(sp)
    sw      s0, 8(sp)
    sw      s1, 4(sp)
    li      s0, MMIO_HIL_STATUS
    li      s1, MMIO_HIL_RX
1:
    lw      t0, 0(s0)
    andi    t0, t0, 2                      ; RX_VALID
    beqz    t0, 2f
    lw      a1, 0(s1)                      ; Pop word from hardware RX FIFO
    la      a0, g_hil_rx_queue
    call    plasma_ring_push
    la      t1, g_hil_rx_total
    lw      t2, 0(t1)
    addi    t2, t2, 1
    sw      t2, 0(t1)
    j       1b
2:
    lw      s1, 4(sp)
    lw      s0, 8(sp)
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

; Pop one received HIL word from kernel ring queue
; Returns a0 = word, a1 = 1 if valid else 0
plasma_drv_hil_pop_rx:
    addi    sp, sp, -16
    sw      ra, 12(sp)
    sw      zero, 0(sp)
    la      a0, g_hil_rx_queue
    mv      a1, sp
    call    plasma_ring_pop
    mv      a1, a0                         ; 1 if valid, 0 if empty
    lw      a0, 0(sp)                      ; popped word
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

plasma_drv_board_id:
    li      t0, MMIO_SYSCTRL_BOARD_ID
    lw      a0, 0(t0)
    andi    a0, a0, 0xFF
    ret

plasma_drv_wdt_kick:
    li      t0, MMIO_WDT_KEY
    li      t1, WDT_KEY_FEED
    sw      t1, 0(t0)
    ret

plasma_drv_trng_u32:
    li      t0, MMIO_RNG_DATA
    lw      a0, 0(t0)
    ret

; int plasma_drv_dma_copy32(uint32_t dst in a0, uint32_t src in a1, uint32_t bytes in a2)
plasma_drv_dma_copy32:
    li      t0, MMIO_DMA0_STATUS
1:
    lw      t1, 0(t0)
    andi    t1, t1, 1
    bnez    t1, 1b
    li      t1, 6
    sw      t1, 0(t0)                      ; W1C DONE | ERR
    li      t2, MMIO_DMA0_SRC
    sw      a1, 0(t2)
    li      t2, MMIO_DMA0_DST
    sw      a0, 0(t2)
    li      t2, MMIO_DMA0_LEN
    sw      a2, 0(t2)
    li      t2, MMIO_DMA0_CTRL
    li      t3, 0x0D                       ; START | INC_SRC | INC_DST
    sw      t3, 0(t2)
2:
    lw      t1, 0(t0)
    andi    t2, t1, 1
    bnez    t2, 2b
    andi    t1, t1, 4                      ; ERR bit
    seqz    a0, t1
    ret
