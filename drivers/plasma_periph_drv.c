/*
 * Plasma RTOS — SYSCTRL Discovery, GPIO, CRC-32, TRNG & DMA0 Drivers
 * SPDX-License-Identifier: Apache-2.0
 */
#include "plasma_drivers.h"
#include "plasma_arch.h"

static uint32_t sw_crc32_ieee(const uint8_t *p, size_t len_bytes) {
    uint32_t crc = 0xFFFFFFFFu;
    size_t i;
    for (i = 0u; i < len_bytes; i++) {
        uint32_t b = (uint32_t)p[i];
        int bit;
        crc ^= b;
        for (bit = 0; bit < 8; bit++) {
            if ((crc & 1u) != 0u) {
                crc = (crc >> 1) ^ 0xEDB88320u;
            } else {
                crc >>= 1;
            }
        }
    }
    return ~crc;
}

void plasma_soc_discover(plasma_soc_caps_t *out_caps) {
    uint32_t cap;
    if (out_caps == NULL) {
        return;
    }
    cap = plasma_arch_mmio_read32(NUCLEUS_SYSCTRL_BASE + 0x10u);
    out_caps->board_id = plasma_arch_mmio_read32(NUCLEUS_SYSCTRL_BASE + 0x00u) & 0xFFu;
    out_caps->clk_freq_hz = plasma_arch_mmio_read32(NUCLEUS_SYSCTRL_BASE + 0x04u);
    if (out_caps->clk_freq_hz == 0u) {
        out_caps->clk_freq_hz = PLASMA_DEFAULT_CLK_HZ;
    }
    out_caps->reset_cause = plasma_arch_mmio_read32(NUCLEUS_SYSCTRL_BASE + 0x08u) & 0x3u;
    out_caps->nucleus_n1_present = ((cap >> 16) == 0x4E31u);
    if (out_caps->nucleus_n1_present) {
        out_caps->tcm_kb = (cap & 0x3Fu) * 4u;
        out_caps->has_fpu = ((cap & (1u << 6)) != 0u);
        out_caps->has_sdram = ((cap & (1u << 7)) != 0u);
        out_caps->has_wdt = ((cap & (1u << 8)) != 0u);
        out_caps->has_pwm = ((cap & (1u << 9)) != 0u);
        out_caps->has_crc_trng = ((cap & (1u << 10)) != 0u);
    } else {
        out_caps->tcm_kb = 64u;
        out_caps->has_fpu = ((plasma_arch_csr_read(MS32_CSR_EXT_MASK) & 0x40u) != 0u);
        out_caps->has_sdram = false;
        out_caps->has_wdt = false;
        out_caps->has_pwm = false;
        out_caps->has_crc_trng = false;
    }
}

uint32_t plasma_soc_uptime_us(void) {
    return plasma_arch_mmio_read32(NUCLEUS_SYSCTRL_BASE + 0x14u);
}

void plasma_gpio_config(uint32_t out_mask, uint32_t rise_irq_mask) {
    plasma_arch_mmio_write32(NUCLEUS_GPIO_BASE + 0x08u, out_mask);
    plasma_arch_mmio_write32(NUCLEUS_GPIO_BASE + 0x0Cu, rise_irq_mask);
}

void plasma_gpio_write(uint32_t value) {
    plasma_arch_mmio_write32(NUCLEUS_GPIO_BASE + 0x04u, value);
}

uint32_t plasma_gpio_read(void) {
    return plasma_arch_mmio_read32(NUCLEUS_GPIO_BASE + 0x00u);
}

uint32_t plasma_gpio_isr(void) {
    uint32_t pend = plasma_arch_mmio_read32(NUCLEUS_GPIO_BASE + 0x10u);
    plasma_arch_mmio_write32(NUCLEUS_GPIO_BASE + 0x10u, pend);
    return pend;
}

uint32_t plasma_crc32_compute(const void *data, size_t len_bytes) {
    const uint8_t *p = (const uint8_t *)data;
    plasma_soc_caps_t caps;
    if (p == NULL) {
        return 0u;
    }
    plasma_soc_discover(&caps);
    if (caps.nucleus_n1_present && caps.has_crc_trng) {
        plasma_arch_mmio_write32(NUCLEUS_CRC_TRNG_BASE + 0x00u, 0xFFFFFFFFu);
        while ((len_bytes >= 4u) && (((uintptr_t)p & 3u) != 0u)) {
            plasma_arch_mmio_write32(NUCLEUS_CRC_TRNG_BASE + 0x08u, (uint32_t)*p++);
            len_bytes--;
        }
        while (len_bytes >= 4u) {
            uint32_t w = ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) |
                         ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
            plasma_arch_mmio_write32(NUCLEUS_CRC_TRNG_BASE + 0x04u, w);
            p += 4;
            len_bytes -= 4u;
        }
        while (len_bytes > 0u) {
            plasma_arch_mmio_write32(NUCLEUS_CRC_TRNG_BASE + 0x08u, (uint32_t)*p++);
            len_bytes--;
        }
        return plasma_arch_mmio_read32(NUCLEUS_CRC_TRNG_BASE + 0x0Cu);
    }
    return sw_crc32_ieee(p, len_bytes);
}

uint32_t plasma_trng_u32(void) {
    return plasma_arch_mmio_read32(NUCLEUS_CRC_TRNG_BASE + 0x14u);
}

plasma_status_t plasma_dma_copy32(uint32_t dst_addr, uint32_t src_addr, uint32_t bytes) {
    if (((dst_addr & 3u) != 0u) || ((src_addr & 3u) != 0u) || ((bytes & 3u) != 0u)) {
        return PLASMA_ERR_INVAL;
    }
    while ((plasma_arch_mmio_read32(NUCLEUS_DMA0_BASE + 0x10u) & DMA_STS_BUSY) != 0u) {
    }
    plasma_arch_mmio_write32(NUCLEUS_DMA0_BASE + 0x10u, DMA_STS_DONE | DMA_STS_ERR);
    plasma_arch_mmio_write32(NUCLEUS_DMA0_BASE + 0x00u, src_addr);
    plasma_arch_mmio_write32(NUCLEUS_DMA0_BASE + 0x04u, dst_addr);
    plasma_arch_mmio_write32(NUCLEUS_DMA0_BASE + 0x08u, bytes);
    plasma_arch_mmio_write32(NUCLEUS_DMA0_BASE + 0x0Cu, DMA_CTRL_START | DMA_CTRL_INC_SRC | DMA_CTRL_INC_DST);
    while ((plasma_arch_mmio_read32(NUCLEUS_DMA0_BASE + 0x10u) & DMA_STS_BUSY) != 0u) {
    }
    if ((plasma_arch_mmio_read32(NUCLEUS_DMA0_BASE + 0x10u) & DMA_STS_ERR) != 0u) {
        return PLASMA_ERR_INVAL;
    }
    return PLASMA_OK;
}
