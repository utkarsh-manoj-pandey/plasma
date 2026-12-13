/*
 * Plasma RTOS — 8 MB SPI NOR Flash Driver & Bitstream-Protected CRC-32 KV Store
 * Hardware Safety Guard: Refuses writes/erases at Flash offset < 0x400000 so
 * Gowin FPGA Bitstream (0x000000..0x1FFFFF) and Boot ROM MS32X slots
 * (0x200000..0x3FFFFF) can never be overwritten from RTOS firmware.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_FLASH_KV_H
#define PLASMA_FLASH_KV_H

#include "plasma_config.h"
#include "plasma_types.h"

#define PLASMA_KV_MAGIC     0x4B563332u /* "KV32" */
#define PLASMA_KV_MAX_VALUE 32u

typedef struct plasma_kv_record {
    uint32_t magic;
    uint32_t seq;
    uint32_t key;
    uint32_t len;
    uint8_t  value[PLASMA_KV_MAX_VALUE];
    uint32_t crc32;
} plasma_kv_record_t;

uint32_t        plasma_spi_flash_read_jedec_id(void);
plasma_status_t plasma_spi_flash_read(uint32_t flash_offset, void *dst, size_t len_bytes);
plasma_status_t plasma_spi_flash_erase_sector(uint32_t flash_offset);
plasma_status_t plasma_spi_flash_program_page(uint32_t flash_offset, const void *src, size_t len_bytes);

plasma_status_t plasma_kv_init(uint32_t bank_a_offset, uint32_t bank_b_offset);
plasma_status_t plasma_kv_put(uint32_t key, const void *data, uint32_t len_bytes);
plasma_status_t plasma_kv_get(uint32_t key, void *out_buf, uint32_t max_len, uint32_t *out_len);

#endif /* PLASMA_FLASH_KV_H */
