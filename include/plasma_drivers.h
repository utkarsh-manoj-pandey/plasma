/*
 * Plasma RTOS — Nucleus Single-Chip SoC Drivers & Dual-Board HIL IPC API
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_DRIVERS_H
#define PLASMA_DRIVERS_H

#include "plasma_types.h"
#include "plasma_sync.h"

typedef struct plasma_soc_caps {
    uint32_t board_id;
    uint32_t clk_freq_hz;
    uint32_t tcm_kb;
    uint32_t reset_cause;
    bool     nucleus_n1_present;
    bool     has_fpu;
    bool     has_sdram;
    bool     has_wdt;
    bool     has_pwm;
    bool     has_crc_trng;
} plasma_soc_caps_t;

/* Framed Dual-Board HIL_LINK IPC Packet (3 x 32-bit words over PMOD1) */
#define PLASMA_HIL_FRAME_MAGIC  0x504Cu  /* "PL" */

typedef struct plasma_hil_frame {
    uint16_t magic;
    uint8_t  src_board;
    uint8_t  msg_type;
    uint32_t seq_num;
    uint32_t payload;
    uint32_t crc32;
} plasma_hil_frame_t;

/* SoC Capability & SYSCTRL */
void            plasma_soc_discover(plasma_soc_caps_t *out_caps);
uint32_t        plasma_soc_uptime_us(void);

/* UART0 Console Driver */
void            plasma_uart_init(uint32_t baud_rate);
void            plasma_uart_putc(char c);
void            plasma_uart_puts(const char *s);
int             plasma_uart_getc_nonblock(void);
void            plasma_uart_rx_isr(void);
int             plasma_uart_read_buffered(uint8_t *out_byte);

/* Timer, Tickless Idle, Windowed Watchdog & 4-Channel PWM */
void            plasma_wdt_start(uint32_t timeout_ms, uint32_t window_ms, bool lock);
void            plasma_wdt_feed(void);
void            plasma_wdt_prewarn_isr(void);
void            plasma_pwm_configure(uint16_t prescaler, uint32_t period_arr, bool center_aligned);
void            plasma_pwm_set_duty(uint8_t channel, uint32_t duty_ccr, bool enable, bool active_low);

/* GPIO, SPI0/XIP, I2C0, DMA0, Hardware IEEE 802.3 CRC-32 & Entropy TRNG */
void            plasma_gpio_config(uint32_t out_mask, uint32_t rise_irq_mask);
void            plasma_gpio_write(uint32_t value);
uint32_t        plasma_gpio_read(void);
uint32_t        plasma_gpio_isr(void);
uint32_t        plasma_crc32_compute(const void *data, size_t len_bytes);
uint32_t        plasma_trng_u32(void);
plasma_status_t plasma_dma_copy32(uint32_t dst_addr, uint32_t src_addr, uint32_t bytes);

/* Dual-Board HIL_LINK Driver & Framed CRC-32 IPC */
void            plasma_hil_init(bool loopback, bool rx_irq_en);
plasma_status_t plasma_hil_send_word(uint32_t word);
plasma_status_t plasma_hil_recv_word(uint32_t *out_word);
void            plasma_hil_rx_isr(void);
plasma_status_t plasma_hil_send_frame(uint8_t msg_type, uint32_t seq, uint32_t payload);
plasma_status_t plasma_hil_recv_frame(plasma_hil_frame_t *out_frame);

#endif /* PLASMA_DRIVERS_H */
