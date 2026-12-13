/*
 * Plasma RTOS — SPI0, I2C0 Master, Async DMA0 & SDRAM Expansion Drivers
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_BUS_DRV_H
#define PLASMA_BUS_DRV_H

#include "plasma_types.h"

typedef void (*plasma_dma_done_cb_t)(bool ok, void *user_arg);

/* SPI0 Master Driver (0xF000_2000, IRQ4) */
void            plasma_spi_init(uint16_t clk_div, uint8_t cpol, uint8_t cpha, bool xip_mode);
uint8_t         plasma_spi_transfer_byte(uint8_t cs_mask, uint8_t tx_byte);
void            plasma_spi_transfer_buf(uint8_t cs_mask, const uint8_t *tx, uint8_t *rx, size_t len);

/* I2C0 Open-Drain Master Driver (0xF000_3000, IRQ5) */
void            plasma_i2c_init(uint16_t clk_div);
bool            plasma_i2c_probe(uint8_t addr7);
plasma_status_t plasma_i2c_write_reg(uint8_t addr7, uint8_t reg, uint8_t val);
plasma_status_t plasma_i2c_read_reg(uint8_t addr7, uint8_t reg, uint8_t *out_val);
uint32_t        plasma_i2c_scan_bus(uint8_t *out_addrs, uint32_t max_addrs);

/* Async DMA0 Engine (0xF000_4000, IRQ6) */
plasma_status_t plasma_dma_start_async(uint32_t dst_addr, uint32_t src_addr, uint32_t bytes,
                                       plasma_dma_done_cb_t cb, void *user_arg);
void            plasma_dma_isr(void);
bool            plasma_dma_is_busy(void);

/* SDRAM Expansion Window Helper (0x2000_0000, Region 7 MPU Grant) */
plasma_status_t plasma_sdram_grant_user_window(uint32_t offset, uint32_t size_bytes);

#endif /* PLASMA_BUS_DRV_H */
