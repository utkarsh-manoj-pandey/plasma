/*
 * Plasma RTOS — 8 MB SPI NOR Flash Driver & Bitstream-Protected CRC-32 KV Store
 * SPDX-License-Identifier: Apache-2.0
 */
#include "plasma_flash_kv.h"
#include "plasma_bus_drv.h"
#include "plasma_drivers.h"
#include "plasma_arch.h"
#include <string.h>

#define FLASH_CS_MASK     1u
#define CMD_READ_DATA     0x03u
#define CMD_WRITE_ENABLE  0x06u
#define CMD_READ_STATUS   0x05u
#define CMD_PAGE_PROGRAM  0x02u
#define CMD_SECTOR_ERASE  0x20u
#define CMD_JEDEC_ID      0x9Fu

static uint32_t g_kv_bank_a = 0u;
static uint32_t g_kv_bank_b = 0u;
static uint32_t g_kv_seq = 0u;
static bool     g_kv_ready = false;

static void flash_cs_select(bool active) {
    plasma_arch_mmio_write32(NUCLEUS_SPI0_BASE + 0x14u, active ? FLASH_CS_MASK : 0u);
}

static bool flash_bounds_safe_write(uint32_t offset, size_t len) {
    if (offset < PLASMA_FLASH_USER_OFFSET) {
        return false; /* Hard protection over Gowin Bitstream & Boot ROM MS32X slots! */
    }
    if ((offset + len < offset) || ((offset + len) > PLASMA_FLASH_TOTAL_BYTES)) {
        return false;
    }
    return true;
}

static void flash_wait_ready(void) {
    uint8_t sr;
    do {
        flash_cs_select(true);
        (void)plasma_spi_transfer_byte(FLASH_CS_MASK, CMD_READ_STATUS);
        sr = plasma_spi_transfer_byte(FLASH_CS_MASK, 0xFFu);
        flash_cs_select(false);
    } while ((sr & 0x01u) != 0u);
}

static void flash_write_enable(void) {
    flash_cs_select(true);
    (void)plasma_spi_transfer_byte(FLASH_CS_MASK, CMD_WRITE_ENABLE);
    flash_cs_select(false);
}

uint32_t plasma_spi_flash_read_jedec_id(void) {
    uint8_t mfg, typ, cap;
    plasma_spi_init(1u, 0u, 0u, false);
    flash_cs_select(true);
    (void)plasma_spi_transfer_byte(FLASH_CS_MASK, CMD_JEDEC_ID);
    mfg = plasma_spi_transfer_byte(FLASH_CS_MASK, 0xFFu);
    typ = plasma_spi_transfer_byte(FLASH_CS_MASK, 0xFFu);
    cap = plasma_spi_transfer_byte(FLASH_CS_MASK, 0xFFu);
    flash_cs_select(false);
    return ((uint32_t)mfg << 16) | ((uint32_t)typ << 8) | (uint32_t)cap;
}

plasma_status_t plasma_spi_flash_read(uint32_t flash_offset, void *dst, size_t len_bytes) {
    uint8_t *out = (uint8_t *)dst;
    size_t i;
    if ((out == NULL) || ((flash_offset + len_bytes) > PLASMA_FLASH_TOTAL_BYTES) ||
        ((flash_offset + len_bytes) < flash_offset)) {
        return PLASMA_ERR_INVAL;
    }

    plasma_spi_init(1u, 0u, 0u, false);
    flash_cs_select(true);
    (void)plasma_spi_transfer_byte(FLASH_CS_MASK, CMD_READ_DATA);
    (void)plasma_spi_transfer_byte(FLASH_CS_MASK, (uint8_t)((flash_offset >> 16) & 0xFFu));
    (void)plasma_spi_transfer_byte(FLASH_CS_MASK, (uint8_t)((flash_offset >> 8) & 0xFFu));
    (void)plasma_spi_transfer_byte(FLASH_CS_MASK, (uint8_t)(flash_offset & 0xFFu));
    for (i = 0u; i < len_bytes; i++) {
        out[i] = plasma_spi_transfer_byte(FLASH_CS_MASK, 0xFFu);
    }
    flash_cs_select(false);
    return PLASMA_OK;
}

plasma_status_t plasma_spi_flash_erase_sector(uint32_t flash_offset) {
    if (!flash_bounds_safe_write(flash_offset, PLASMA_FLASH_SECTOR_BYTES)) {
        return PLASMA_ERR_PERM;
    }
    if ((flash_offset & (PLASMA_FLASH_SECTOR_BYTES - 1u)) != 0u) {
        return PLASMA_ERR_INVAL;
    }

    plasma_spi_init(1u, 0u, 0u, false);
    flash_write_enable();
    flash_cs_select(true);
    (void)plasma_spi_transfer_byte(FLASH_CS_MASK, CMD_SECTOR_ERASE);
    (void)plasma_spi_transfer_byte(FLASH_CS_MASK, (uint8_t)((flash_offset >> 16) & 0xFFu));
    (void)plasma_spi_transfer_byte(FLASH_CS_MASK, (uint8_t)((flash_offset >> 8) & 0xFFu));
    (void)plasma_spi_transfer_byte(FLASH_CS_MASK, (uint8_t)(flash_offset & 0xFFu));
    flash_cs_select(false);
    flash_wait_ready();
    return PLASMA_OK;
}

plasma_status_t plasma_spi_flash_program_page(uint32_t flash_offset, const void *src, size_t len_bytes) {
    const uint8_t *in = (const uint8_t *)src;
    size_t i;
    if ((in == NULL) || (len_bytes == 0u) || (len_bytes > 256u)) {
        return PLASMA_ERR_INVAL;
    }
    if (!flash_bounds_safe_write(flash_offset, len_bytes)) {
        return PLASMA_ERR_PERM;
    }

    plasma_spi_init(1u, 0u, 0u, false);
    flash_write_enable();
    flash_cs_select(true);
    (void)plasma_spi_transfer_byte(FLASH_CS_MASK, CMD_PAGE_PROGRAM);
    (void)plasma_spi_transfer_byte(FLASH_CS_MASK, (uint8_t)((flash_offset >> 16) & 0xFFu));
    (void)plasma_spi_transfer_byte(FLASH_CS_MASK, (uint8_t)((flash_offset >> 8) & 0xFFu));
    (void)plasma_spi_transfer_byte(FLASH_CS_MASK, (uint8_t)(flash_offset & 0xFFu));
    for (i = 0u; i < len_bytes; i++) {
        (void)plasma_spi_transfer_byte(FLASH_CS_MASK, in[i]);
    }
    flash_cs_select(false);
    flash_wait_ready();
    return PLASMA_OK;
}

static uint32_t kv_record_crc(const plasma_kv_record_t *rec) {
    return plasma_crc32_compute(rec, sizeof(plasma_kv_record_t) - sizeof(uint32_t));
}

plasma_status_t plasma_kv_init(uint32_t bank_a_offset, uint32_t bank_b_offset) {
    if (!flash_bounds_safe_write(bank_a_offset, PLASMA_FLASH_SECTOR_BYTES) ||
        !flash_bounds_safe_write(bank_b_offset, PLASMA_FLASH_SECTOR_BYTES)) {
        return PLASMA_ERR_PERM;
    }
    g_kv_bank_a = bank_a_offset;
    g_kv_bank_b = bank_b_offset;
    g_kv_seq = 0u;
    g_kv_ready = true;
    return PLASMA_OK;
}

plasma_status_t plasma_kv_put(uint32_t key, const void *data, uint32_t len_bytes) {
    plasma_kv_record_t rec;
    uint32_t target_bank;
    plasma_status_t st;

    if ((!g_kv_ready) || (data == NULL) || (len_bytes > PLASMA_KV_MAX_VALUE)) {
        return PLASMA_ERR_INVAL;
    }

    memset(&rec, 0, sizeof(rec));
    g_kv_seq++;
    rec.magic = PLASMA_KV_MAGIC;
    rec.seq = g_kv_seq;
    rec.key = key;
    rec.len = len_bytes;
    memcpy(rec.value, data, len_bytes);
    rec.crc32 = kv_record_crc(&rec);

    target_bank = ((g_kv_seq & 1u) != 0u) ? g_kv_bank_a : g_kv_bank_b;
    st = plasma_spi_flash_erase_sector(target_bank);
    if (st != PLASMA_OK) {
        return st;
    }
    return plasma_spi_flash_program_page(target_bank, &rec, sizeof(rec));
}

plasma_status_t plasma_kv_get(uint32_t key, void *out_buf, uint32_t max_len, uint32_t *out_len) {
    plasma_kv_record_t rec_a, rec_b, *best = NULL;
    bool ok_a, ok_b;

    if ((!g_kv_ready) || (out_buf == NULL)) {
        return PLASMA_ERR_INVAL;
    }
    (void)plasma_spi_flash_read(g_kv_bank_a, &rec_a, sizeof(rec_a));
    (void)plasma_spi_flash_read(g_kv_bank_b, &rec_b, sizeof(rec_b));

    ok_a = (rec_a.magic == PLASMA_KV_MAGIC) && (rec_a.key == key) &&
           (rec_a.len <= PLASMA_KV_MAX_VALUE) && (kv_record_crc(&rec_a) == rec_a.crc32);
    ok_b = (rec_b.magic == PLASMA_KV_MAGIC) && (rec_b.key == key) &&
           (rec_b.len <= PLASMA_KV_MAX_VALUE) && (kv_record_crc(&rec_b) == rec_b.crc32);

    if (ok_a && ok_b) {
        best = (rec_a.seq >= rec_b.seq) ? &rec_a : &rec_b;
    } else if (ok_a) {
        best = &rec_a;
    } else if (ok_b) {
        best = &rec_b;
    } else {
        return PLASMA_ERR_EMPTY;
    }

    if (best->len > max_len) {
        return PLASMA_ERR_NOMEM;
    }
    memcpy(out_buf, best->value, best->len);
    if (out_len != NULL) {
        *out_len = best->len;
    }
    return PLASMA_OK;
}
