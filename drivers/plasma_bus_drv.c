/*
 * Plasma RTOS — SPI0, I2C0 Master, Async DMA0 (IRQ6) & SDRAM Window Drivers
 * SPDX-License-Identifier: Apache-2.0
 */
#include "plasma_bus_drv.h"
#include "plasma_mpu.h"
#include "plasma_drivers.h"
#include "plasma_arch.h"

static plasma_dma_done_cb_t g_dma_cb = NULL;
static void                *g_dma_arg = NULL;

void plasma_spi_init(uint16_t clk_div, uint8_t cpol, uint8_t cpha, bool xip_mode) {
    uint32_t ctrl = SPI_CTRL_ENABLE;
    if (cpol != 0u) { ctrl |= SPI_CTRL_CPOL; }
    if (cpha != 0u) { ctrl |= SPI_CTRL_CPHA; }
    if (xip_mode)   { ctrl |= SPI_CTRL_XIP_MODE; }
    plasma_arch_mmio_write32(NUCLEUS_SPI0_BASE + 0x10u, (uint32_t)clk_div);
    plasma_arch_mmio_write32(NUCLEUS_SPI0_BASE + 0x00u, ctrl);
}

uint8_t plasma_spi_transfer_byte(uint8_t cs_mask, uint8_t tx_byte) {
    while ((plasma_arch_mmio_read32(NUCLEUS_SPI0_BASE + 0x04u) & SPI_STS_BUSY) != 0u) {
    }
    if (cs_mask != 0u) {
        plasma_arch_mmio_write32(NUCLEUS_SPI0_BASE + 0x14u, (uint32_t)(cs_mask & 0xFu));
    }
    plasma_arch_mmio_write32(NUCLEUS_SPI0_BASE + 0x08u, (uint32_t)tx_byte);
    while ((plasma_arch_mmio_read32(NUCLEUS_SPI0_BASE + 0x04u) & SPI_STS_BUSY) != 0u) {
    }
    return (uint8_t)(plasma_arch_mmio_read32(NUCLEUS_SPI0_BASE + 0x0Cu) & 0xFFu);
}

void plasma_spi_transfer_buf(uint8_t cs_mask, const uint8_t *tx, uint8_t *rx, size_t len) {
    size_t i;
    for (i = 0u; i < len; i++) {
        uint8_t b = plasma_spi_transfer_byte(cs_mask, (tx != NULL) ? tx[i] : 0xFFu);
        if (rx != NULL) {
            rx[i] = b;
        }
    }
}

void plasma_i2c_init(uint16_t clk_div) {
    plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x0Cu, (clk_div == 0u) ? 1u : (uint32_t)clk_div);
}

static bool i2c_wait_ack(void) {
    uint32_t st;
    while (((st = plasma_arch_mmio_read32(NUCLEUS_I2C0_BASE + 0x04u)) & I2C_STS_BUSY) != 0u) {
    }
    plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x04u, I2C_STS_DONE);
    return (st & I2C_STS_RX_NACK) == 0u;
}

bool plasma_i2c_probe(uint8_t addr7) {
    bool ack;
    plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x08u, ((uint32_t)addr7 << 1u) | 0u);
    plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x00u, I2C_CMD_START | I2C_CMD_WRITE);
    ack = i2c_wait_ack();
    plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x00u, I2C_CMD_STOP);
    (void)i2c_wait_ack();
    return ack;
}

plasma_status_t plasma_i2c_write_reg(uint8_t addr7, uint8_t reg, uint8_t val) {
    bool ok;
    plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x08u, ((uint32_t)addr7 << 1u) | 0u);
    plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x00u, I2C_CMD_START | I2C_CMD_WRITE);
    ok = i2c_wait_ack();
    if (ok) {
        plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x08u, (uint32_t)reg);
        plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x00u, I2C_CMD_WRITE);
        ok = i2c_wait_ack();
    }
    if (ok) {
        plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x08u, (uint32_t)val);
        plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x00u, I2C_CMD_WRITE);
        ok = i2c_wait_ack();
    }
    plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x00u, I2C_CMD_STOP);
    (void)i2c_wait_ack();
    return ok ? PLASMA_OK : PLASMA_ERR_IO;
}

plasma_status_t plasma_i2c_read_reg(uint8_t addr7, uint8_t reg, uint8_t *out_val) {
    bool ok;
    if (out_val == NULL) {
        return PLASMA_ERR_INVAL;
    }
    plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x08u, ((uint32_t)addr7 << 1u) | 0u);
    plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x00u, I2C_CMD_START | I2C_CMD_WRITE);
    ok = i2c_wait_ack();
    if (ok) {
        plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x08u, (uint32_t)reg);
        plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x00u, I2C_CMD_WRITE);
        ok = i2c_wait_ack();
    }
    if (ok) {
        plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x08u, ((uint32_t)addr7 << 1u) | 1u);
        plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x00u, I2C_CMD_START | I2C_CMD_WRITE);
        ok = i2c_wait_ack();
    }
    if (ok) {
        plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x00u, I2C_CMD_READ | I2C_CMD_ACK_OUT);
        (void)i2c_wait_ack();
        *out_val = (uint8_t)(plasma_arch_mmio_read32(NUCLEUS_I2C0_BASE + 0x08u) & 0xFFu);
    }
    plasma_arch_mmio_write32(NUCLEUS_I2C0_BASE + 0x00u, I2C_CMD_STOP);
    (void)i2c_wait_ack();
    return ok ? PLASMA_OK : PLASMA_ERR_IO;
}

uint32_t plasma_i2c_scan_bus(uint8_t *out_addrs, uint32_t max_addrs) {
    uint8_t addr;
    uint32_t found = 0u;
    for (addr = 0x08u; addr <= 0x77u; addr++) {
        if (plasma_i2c_probe(addr)) {
            if ((out_addrs != NULL) && (found < max_addrs)) {
                out_addrs[found] = addr;
            }
            found++;
        }
    }
    return found;
}

plasma_status_t plasma_dma_start_async(uint32_t dst_addr, uint32_t src_addr, uint32_t bytes,
                                       plasma_dma_done_cb_t cb, void *user_arg) {
    if (((dst_addr & 3u) != 0u) || ((src_addr & 3u) != 0u) || ((bytes & 3u) != 0u)) {
        return PLASMA_ERR_INVAL;
    }
    if (plasma_dma_is_busy()) {
        return PLASMA_ERR_BUSY;
    }
    g_dma_cb = cb;
    g_dma_arg = user_arg;
    plasma_arch_mmio_write32(NUCLEUS_DMA0_BASE + 0x10u, DMA_STS_DONE | DMA_STS_ERR);
    plasma_arch_mmio_write32(NUCLEUS_DMA0_BASE + 0x00u, src_addr);
    plasma_arch_mmio_write32(NUCLEUS_DMA0_BASE + 0x04u, dst_addr);
    plasma_arch_mmio_write32(NUCLEUS_DMA0_BASE + 0x08u, bytes);
    plasma_arch_mmio_write32(NUCLEUS_DMA0_BASE + 0x0Cu,
                             DMA_CTRL_START | DMA_CTRL_IRQ_EN | DMA_CTRL_INC_SRC | DMA_CTRL_INC_DST);
    return PLASMA_OK;
}

void plasma_dma_isr(void) {
    uint32_t st = plasma_arch_mmio_read32(NUCLEUS_DMA0_BASE + 0x10u);
    bool ok = (st & DMA_STS_ERR) == 0u;
    plasma_arch_mmio_write32(NUCLEUS_DMA0_BASE + 0x10u, DMA_STS_DONE | DMA_STS_ERR);
    if (g_dma_cb != NULL) {
        plasma_dma_done_cb_t cb = g_dma_cb;
        void *arg = g_dma_arg;
        g_dma_cb = NULL;
        cb(ok, arg);
    }
}

bool plasma_dma_is_busy(void) {
    return (plasma_arch_mmio_read32(NUCLEUS_DMA0_BASE + 0x10u) & DMA_STS_BUSY) != 0u;
}

plasma_status_t plasma_sdram_grant_user_window(uint32_t offset, uint32_t size_bytes) {
    plasma_soc_caps_t caps;
    uint32_t b = 0u, l = 0u;
    plasma_soc_discover(&caps);
    if (!caps.has_sdram) {
        return PLASMA_ERR_PERM;
    }
    if (plasma_mpu_format_region(MS32_EXT_SDRAM_BASE + offset, size_bytes,
                                 MS32_MPU_EN | MS32_MPU_R | MS32_MPU_W | MS32_MPU_USER | MS32_MPU_CACHE,
                                 &b, &l) != PLASMA_OK) {
        return PLASMA_ERR_INVAL;
    }
    return plasma_mpu_set_dynamic_region(PLASMA_MPU_REG_EXT_WINDOW, b, l);
}
