/*
 * Plasma RTOS — Dual-Board PMOD HIL_LINK Driver (0xF000_8000, IRQ7)
 * SPDX-License-Identifier: Apache-2.0
 */
#include "plasma_drivers.h"
#include "plasma_arch.h"

static plasma_msg_queue_t g_hil_rx_q;
static bool               g_hil_q_init = false;

void plasma_hil_init(bool loopback, bool rx_irq_en) {
    uint32_t ctrl = 0u;
    (void)plasma_queue_init(&g_hil_rx_q, PLASMA_QUEUE_CAP);
    g_hil_q_init = true;
    if (loopback) {
        ctrl |= HIL_CTRL_LOOPBACK;
    }
    if (rx_irq_en) {
        ctrl |= HIL_CTRL_RX_IRQ_EN;
    }
    plasma_arch_mmio_write32(NUCLEUS_HIL_BASE + 0x08u, HIL_STS_RX_OVERRUN);
    plasma_arch_mmio_write32(NUCLEUS_HIL_BASE + 0x0Cu, ctrl);
}

plasma_status_t plasma_hil_send_word(uint32_t word) {
    if ((plasma_arch_mmio_read32(NUCLEUS_HIL_BASE + 0x08u) & HIL_STS_TX_READY) == 0u) {
        return PLASMA_ERR_BUSY;
    }
    plasma_arch_mmio_write32(NUCLEUS_HIL_BASE + 0x00u, word);
    return PLASMA_OK;
}

void plasma_hil_rx_isr(void) {
    if (!g_hil_q_init) {
        (void)plasma_queue_init(&g_hil_rx_q, PLASMA_QUEUE_CAP);
        g_hil_q_init = true;
    }
    while ((plasma_arch_mmio_read32(NUCLEUS_HIL_BASE + 0x08u) & HIL_STS_RX_VALID) != 0u) {
        uint32_t word = plasma_arch_mmio_read32(NUCLEUS_HIL_BASE + 0x04u);
        (void)plasma_queue_send(&g_hil_rx_q, word);
    }
}

plasma_status_t plasma_hil_recv_word(uint32_t *out_word) {
    if (out_word == NULL) {
        return PLASMA_ERR_INVAL;
    }
    if (g_hil_q_init && (plasma_queue_recv(&g_hil_rx_q, out_word) == PLASMA_OK)) {
        return PLASMA_OK;
    }
    if ((plasma_arch_mmio_read32(NUCLEUS_HIL_BASE + 0x08u) & HIL_STS_RX_VALID) != 0u) {
        *out_word = plasma_arch_mmio_read32(NUCLEUS_HIL_BASE + 0x04u);
        return PLASMA_OK;
    }
    return PLASMA_ERR_EMPTY;
}
