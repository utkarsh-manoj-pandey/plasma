/*
 * Plasma RTOS — Interrupt-Driven UART0 Console Driver (0xF000_0000, IRQ2)
 * SPDX-License-Identifier: Apache-2.0
 */
#include "plasma_drivers.h"
#include "plasma_arch.h"

#define PLASMA_UART_RX_RING_CAP 64u

static uint8_t  g_uart_rx_ring[PLASMA_UART_RX_RING_CAP];
static uint32_t g_uart_rx_head = 0u;
static uint32_t g_uart_rx_tail = 0u;
static uint32_t g_uart_rx_count = 0u;

void plasma_uart_init(uint32_t baud_rate) {
    uint32_t clk = plasma_arch_mmio_read32(NUCLEUS_SYSCTRL_BASE + 0x04u);
    uint32_t div;
    if (clk == 0u) {
        clk = PLASMA_DEFAULT_CLK_HZ;
    }
    div = (baud_rate != 0u) ? (clk / baud_rate) : 1u;
    if (div == 0u) {
        div = 1u;
    }
    plasma_arch_mmio_write32(NUCLEUS_UART0_BASE + 0x0Cu, div & 0xFFFFu);
    plasma_arch_mmio_write32(NUCLEUS_UART0_BASE + 0x08u, UART_STS_RX_OVERRUN);
    plasma_arch_mmio_write32(NUCLEUS_UART0_BASE + 0x10u, UART_IRQ_RX_EN);
    g_uart_rx_head = 0u;
    g_uart_rx_tail = 0u;
    g_uart_rx_count = 0u;
}

void plasma_uart_putc(char c) {
    while ((plasma_arch_mmio_read32(NUCLEUS_UART0_BASE + 0x08u) & UART_STS_TX_READY) == 0u) {
    }
    plasma_arch_mmio_write32(NUCLEUS_UART0_BASE + 0x00u, (uint32_t)(uint8_t)c);
}

void plasma_uart_puts(const char *s) {
    if (s == NULL) {
        return;
    }
    while (*s != '\0') {
        if (*s == '\n') {
            plasma_uart_putc('\r');
        }
        plasma_uart_putc(*s++);
    }
}

int plasma_uart_getc_nonblock(void) {
    if ((plasma_arch_mmio_read32(NUCLEUS_UART0_BASE + 0x08u) & UART_STS_RX_VALID) == 0u) {
        return -1;
    }
    return (int)(plasma_arch_mmio_read32(NUCLEUS_UART0_BASE + 0x04u) & 0xFFu);
}

void plasma_uart_rx_isr(void) {
    while ((plasma_arch_mmio_read32(NUCLEUS_UART0_BASE + 0x08u) & UART_STS_RX_VALID) != 0u) {
        uint8_t ch = (uint8_t)(plasma_arch_mmio_read32(NUCLEUS_UART0_BASE + 0x04u) & 0xFFu);
        if (g_uart_rx_count < PLASMA_UART_RX_RING_CAP) {
            g_uart_rx_ring[g_uart_rx_head] = ch;
            g_uart_rx_head = (g_uart_rx_head + 1u) % PLASMA_UART_RX_RING_CAP;
            g_uart_rx_count++;
        }
    }
}

int plasma_uart_read_buffered(uint8_t *out_byte) {
    if ((out_byte == NULL) || (g_uart_rx_count == 0u)) {
        return -1;
    }
    *out_byte = g_uart_rx_ring[g_uart_rx_tail];
    g_uart_rx_tail = (g_uart_rx_tail + 1u) % PLASMA_UART_RX_RING_CAP;
    g_uart_rx_count--;
    return 0;
}
