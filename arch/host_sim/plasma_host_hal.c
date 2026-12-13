/*
 * Plasma RTOS — Host-Simulated MS32 + Nucleus SoC Backend Implementation
 * SPDX-License-Identifier: Apache-2.0
 */
#include "plasma_arch.h"
#include "plasma_kernel.h"
#include <string.h>

#ifdef PLASMA_HOST_SIM

plasma_host_sim_state_t g_plasma_host_sim;

static uint32_t host_crc32_step_byte(uint32_t state, uint8_t byte) {
    uint32_t c = state ^ (uint32_t)byte;
    for (int bit = 0; bit < 8; bit++) {
        if ((c & 1u) != 0u) {
            c = (c >> 1) ^ 0xEDB88320u;
        } else {
            c >>= 1;
        }
    }
    return c;
}

static void host_spi_cs_reset(void) {
    g_plasma_host_sim.spi_cmd_len = 0u;
    g_plasma_host_sim.spi_active_cmd = 0u;
}

static void host_spi_tx_byte(uint8_t tx) {
    if (g_plasma_host_sim.spi_cs_mask == 0u) {
        g_plasma_host_sim.spi_rx_byte = 0xFFu;
        host_spi_cs_reset();
        return;
    }

    if (g_plasma_host_sim.spi_cmd_len == 0u) {
        g_plasma_host_sim.spi_active_cmd = tx;
        g_plasma_host_sim.spi_cmd_buf[0] = tx;
        g_plasma_host_sim.spi_cmd_len = 1u;
        g_plasma_host_sim.spi_rx_byte = 0xFFu;
        if (tx == 0x06u) {
            g_plasma_host_sim.spi_wren = true;
        }
        return;
    }

    uint8_t cmd = g_plasma_host_sim.spi_active_cmd;
    uint32_t pos = g_plasma_host_sim.spi_cmd_len;
    if (pos < 8u) {
        g_plasma_host_sim.spi_cmd_buf[pos] = tx;
    }
    g_plasma_host_sim.spi_cmd_len++;

    if (cmd == 0x9Fu) {
        /* JEDEC ID: Winbond W25Q64JV -> 0xEF, 0x40, 0x17 */
        if (pos == 1u) { g_plasma_host_sim.spi_rx_byte = 0xEFu; }
        else if (pos == 2u) { g_plasma_host_sim.spi_rx_byte = 0x40u; }
        else if (pos == 3u) { g_plasma_host_sim.spi_rx_byte = 0x17u; }
        else { g_plasma_host_sim.spi_rx_byte = 0xFFu; }
    } else if (cmd == 0x05u) {
        /* RDSR: bit0=WIP(0), bit1=WEL */
        g_plasma_host_sim.spi_rx_byte = g_plasma_host_sim.spi_wren ? 0x02u : 0x00u;
    } else if ((cmd == 0x03u) || (cmd == 0x20u) || (cmd == 0x02u)) {
        if (pos < 4u) {
            g_plasma_host_sim.spi_rx_byte = 0xFFu;
            if (pos == 3u) {
                g_plasma_host_sim.spi_cur_addr =
                    ((uint32_t)g_plasma_host_sim.spi_cmd_buf[1] << 16) |
                    ((uint32_t)g_plasma_host_sim.spi_cmd_buf[2] << 8) |
                    ((uint32_t)g_plasma_host_sim.spi_cmd_buf[3]);
                if ((cmd == 0x20u) && g_plasma_host_sim.spi_wren) {
                    if ((g_plasma_host_sim.spi_cur_addr >= PLASMA_FLASH_USER_OFFSET) &&
                        (g_plasma_host_sim.spi_cur_addr + PLASMA_FLASH_SECTOR_BYTES <=
                         PLASMA_FLASH_USER_OFFSET + PLASMA_HOST_FLASH_SIZE)) {
                        uint32_t off = (g_plasma_host_sim.spi_cur_addr - PLASMA_FLASH_USER_OFFSET) &
                                       ~(PLASMA_FLASH_SECTOR_BYTES - 1u);
                        memset(&g_plasma_host_sim.flash_mem[off], 0xFF, PLASMA_FLASH_SECTOR_BYTES);
                    }
                    g_plasma_host_sim.spi_wren = false;
                }
            }
        } else {
            uint32_t addr = g_plasma_host_sim.spi_cur_addr;
            if ((addr >= PLASMA_FLASH_USER_OFFSET) &&
                (addr < PLASMA_FLASH_USER_OFFSET + PLASMA_HOST_FLASH_SIZE)) {
                uint32_t idx = addr - PLASMA_FLASH_USER_OFFSET;
                if (cmd == 0x03u) {
                    g_plasma_host_sim.spi_rx_byte = g_plasma_host_sim.flash_mem[idx];
                } else if ((cmd == 0x02u) && g_plasma_host_sim.spi_wren) {
                    g_plasma_host_sim.flash_mem[idx] &= tx; /* NOR flash 1->0 program */
                }
            } else {
                g_plasma_host_sim.spi_rx_byte = 0xFFu;
            }
            g_plasma_host_sim.spi_cur_addr++;
        }
    } else {
        g_plasma_host_sim.spi_rx_byte = 0xFFu;
    }
}

void plasma_host_sim_reset(uint32_t board_id, uint32_t clk_hz, uint32_t tcm_kb, bool has_fpu) {
    memset(&g_plasma_host_sim, 0, sizeof(g_plasma_host_sim));
    memset(g_plasma_host_sim.flash_mem, 0xFF, sizeof(g_plasma_host_sim.flash_mem));
    g_plasma_host_sim.psw = MS32_PSW_PRIV | MS32_PSW_AUTO_SP | (has_fpu ? MS32_PSW_FPU_EN : 0u);
    g_plasma_host_sim.irq_prio[0] = 0x11111111u;
    g_plasma_host_sim.irq_prio[1] = 0x11111111u;
    g_plasma_host_sim.irq_prio[2] = 0x11111111u;
    g_plasma_host_sim.irq_prio[3] = 0x11111111u;
    g_plasma_host_sim.timecmp_cycles = 0xFFFFFFFFFFFFFFFFULL;
    g_plasma_host_sim.mpu_cfg = 8u;

    g_plasma_host_sim.board_id = board_id & 0xFFu;
    g_plasma_host_sim.clk_freq_hz = (clk_hz != 0u) ? clk_hz : 50000000u;
    g_plasma_host_sim.soc_capability = (0x4E31u << 16) | (1u << 10) | (1u << 9) | (1u << 8) |
                                       (1u << 7) | ((has_fpu ? 1u : 0u) << 6) | ((tcm_kb / 4u) & 0x3Fu);
    g_plasma_host_sim.uart_baud_div = g_plasma_host_sim.clk_freq_hz / 115200u;
    g_plasma_host_sim.uart_status = UART_STS_TX_READY | UART_STS_TX_IDLE;
    g_plasma_host_sim.wdt_load = g_plasma_host_sim.clk_freq_hz;
    g_plasma_host_sim.wdt_count = g_plasma_host_sim.clk_freq_hz;
    g_plasma_host_sim.wdt_ctrl = WDT_CTRL_RST_EN | WDT_CTRL_PREWARN_IRQ_EN;
    g_plasma_host_sim.crc_state = 0xFFFFFFFFu;
    g_plasma_host_sim.rng_seed = 0xA5A55A5Au ^ board_id;
    g_plasma_host_sim.hil_ctrl = HIL_CTRL_RX_IRQ_EN;
    g_plasma_host_sim.hil_status = HIL_STS_TX_READY | HIL_STS_LINK_UP;
    g_plasma_host_sim.i2c_target_addr = 0x50u;
    g_plasma_host_sim.i2c_regs[0x00] = 0xA5u;
}

void plasma_host_sim_trigger_wdt_reset_preserve_scratch(void) {
    uint32_t saved_scratch = g_plasma_host_sim.sysctrl_scratch;
    uint32_t board = g_plasma_host_sim.board_id;
    uint32_t clk = g_plasma_host_sim.clk_freq_hz;
    uint32_t tcm = (g_plasma_host_sim.soc_capability & 0x3Fu) * 4u;
    bool fpu = (g_plasma_host_sim.soc_capability & (1u << 6)) != 0u;
    plasma_host_sim_reset(board, clk, tcm, fpu);
    g_plasma_host_sim.sysctrl_scratch = saved_scratch;
    g_plasma_host_sim.reset_cause = 2u; /* WDT reset */
}

void plasma_host_sim_advance_time(uint64_t delta_cycles) {
    g_plasma_host_sim.time_cycles += delta_cycles;
    g_plasma_host_sim.cycle_cnt += delta_cycles;
    g_plasma_host_sim.instret_cnt += (delta_cycles * 3u) / 4u;
    if (g_plasma_host_sim.time_cycles >= g_plasma_host_sim.timecmp_cycles) {
        g_plasma_host_sim.irq_pend |= (1u << MS32_IRQ_TIMER);
    } else {
        g_plasma_host_sim.irq_pend &= ~(1u << MS32_IRQ_TIMER);
    }
    if ((g_plasma_host_sim.wdt_ctrl & WDT_CTRL_EN) != 0u) {
        if (delta_cycles >= (uint64_t)g_plasma_host_sim.wdt_count) {
            g_plasma_host_sim.wdt_count = 0u;
        } else {
            g_plasma_host_sim.wdt_count -= (uint32_t)delta_cycles;
        }
        if (g_plasma_host_sim.wdt_count <= (g_plasma_host_sim.wdt_load / 2u)) {
            g_plasma_host_sim.wdt_status |= WDT_STS_PREWARN_PEND;
            g_plasma_host_sim.irq_pend |= (1u << NUCLEUS_IRQ_WDT);
        }
    }
}

void plasma_host_sim_inject_hil_word(uint32_t word) {
    if (g_plasma_host_sim.hil_rx_cnt < PLASMA_HOST_HIL_FIFO_CAP) {
        g_plasma_host_sim.hil_rx_fifo[g_plasma_host_sim.hil_rx_head] = word;
        g_plasma_host_sim.hil_rx_head = (g_plasma_host_sim.hil_rx_head + 1u) % PLASMA_HOST_HIL_FIFO_CAP;
        g_plasma_host_sim.hil_rx_cnt++;
        g_plasma_host_sim.hil_status |= HIL_STS_RX_VALID;
        g_plasma_host_sim.irq_pend |= (1u << MS32_IRQ_HIL_LINK);
    } else {
        g_plasma_host_sim.hil_status |= HIL_STS_RX_OVERRUN;
    }
}

void plasma_host_sim_inject_uart_rx(uint8_t ch) {
    if (g_plasma_host_sim.uart_rx_cnt < 64u) {
        g_plasma_host_sim.uart_rx_buf[g_plasma_host_sim.uart_rx_head] = ch;
        g_plasma_host_sim.uart_rx_head = (g_plasma_host_sim.uart_rx_head + 1u) % 64u;
        g_plasma_host_sim.uart_rx_cnt++;
        g_plasma_host_sim.uart_status |= UART_STS_RX_VALID;
        g_plasma_host_sim.irq_pend |= (1u << MS32_IRQ_UART0);
    } else {
        g_plasma_host_sim.uart_status |= UART_STS_RX_OVERRUN;
    }
}

void plasma_host_sim_inject_uart_str(const char *s) {
    if (s == NULL) {
        return;
    }
    while (*s != '\0') {
        plasma_host_sim_inject_uart_rx((uint8_t)*s++);
    }
}

uint32_t plasma_arch_csr_read(uint16_t csr_addr) {
    if ((csr_addr >= MS32_CSR_MPU_BASE0) && (csr_addr <= MS32_CSR_MPU_BASE7)) {
        return g_plasma_host_sim.mpu_base[csr_addr - MS32_CSR_MPU_BASE0];
    }
    if ((csr_addr >= MS32_CSR_MPU_LIMIT0) && (csr_addr <= MS32_CSR_MPU_LIMIT7)) {
        return g_plasma_host_sim.mpu_limit[csr_addr - MS32_CSR_MPU_LIMIT0];
    }
    switch (csr_addr) {
        case MS32_CSR_ISA_ID:   return MS32_ISA_ID_VALUE;
        case MS32_CSR_EXT_MASK: return (g_plasma_host_sim.soc_capability & (1u << 6)) ? 0x7Fu : 0x3Fu;
        case MS32_CSR_IMPL_ID:  return 0x4E550100u;
        case MS32_CSR_HART_ID:  return g_plasma_host_sim.board_id;
        case MS32_CSR_PSW:      return g_plasma_host_sim.psw;
        case MS32_CSR_EPSW:     return g_plasma_host_sim.epsw;
        case MS32_CSR_EPC:      return g_plasma_host_sim.epc;
        case MS32_CSR_ECAUSE:   return g_plasma_host_sim.ecause;
        case MS32_CSR_ETVAL:    return g_plasma_host_sim.etval;
        case MS32_CSR_VTBASE:   return g_plasma_host_sim.vtbase;
        case MS32_CSR_KSP:      return g_plasma_host_sim.ksp;
        case MS32_CSR_USP:      return g_plasma_host_sim.usp;
        case MS32_CSR_IRQ_EN:   return g_plasma_host_sim.irq_en;
        case MS32_CSR_IRQ_PEND: return g_plasma_host_sim.irq_pend;
        case MS32_CSR_CYCLE:    return (uint32_t)(g_plasma_host_sim.cycle_cnt & 0xFFFFFFFFu);
        case MS32_CSR_CYCLEH:   return (uint32_t)(g_plasma_host_sim.cycle_cnt >> 32);
        case MS32_CSR_TIME:     return (uint32_t)(g_plasma_host_sim.time_cycles & 0xFFFFFFFFu);
        case MS32_CSR_TIMEH:    return (uint32_t)(g_plasma_host_sim.time_cycles >> 32);
        case MS32_CSR_TIMECMP:  return (uint32_t)(g_plasma_host_sim.timecmp_cycles & 0xFFFFFFFFu);
        case MS32_CSR_TIMECMPH: return (uint32_t)(g_plasma_host_sim.timecmp_cycles >> 32);
        case MS32_CSR_INSTRET:  return (uint32_t)(g_plasma_host_sim.instret_cnt & 0xFFFFFFFFu);
        case MS32_CSR_INSTRETH: return (uint32_t)(g_plasma_host_sim.instret_cnt >> 32);
        case MS32_CSR_MPU_CFG:  return g_plasma_host_sim.mpu_cfg;
        default:                return 0u;
    }
}

void plasma_arch_csr_write(uint16_t csr_addr, uint32_t value) {
    if ((csr_addr >= MS32_CSR_MPU_BASE0) && (csr_addr <= MS32_CSR_MPU_BASE7)) {
        uint8_t idx = (uint8_t)(csr_addr - MS32_CSR_MPU_BASE0);
        if ((g_plasma_host_sim.mpu_base[idx] & MS32_MPU_LOCK) == 0u) {
            g_plasma_host_sim.mpu_base[idx] = value;
        }
        return;
    }
    if ((csr_addr >= MS32_CSR_MPU_LIMIT0) && (csr_addr <= MS32_CSR_MPU_LIMIT7)) {
        uint8_t idx = (uint8_t)(csr_addr - MS32_CSR_MPU_LIMIT0);
        if ((g_plasma_host_sim.mpu_base[idx] & MS32_MPU_LOCK) == 0u) {
            g_plasma_host_sim.mpu_limit[idx] = value;
        }
        return;
    }
    switch (csr_addr) {
        case MS32_CSR_PSW:      g_plasma_host_sim.psw = value; break;
        case MS32_CSR_EPSW:     g_plasma_host_sim.epsw = value; break;
        case MS32_CSR_EPC:      g_plasma_host_sim.epc = value; break;
        case MS32_CSR_VTBASE:   g_plasma_host_sim.vtbase = value; break;
        case MS32_CSR_KSP:      g_plasma_host_sim.ksp = value; break;
        case MS32_CSR_USP:      g_plasma_host_sim.usp = value; break;
        case MS32_CSR_IRQ_EN:   g_plasma_host_sim.irq_en = value; break;
        case MS32_CSR_IRQ_PEND:
            g_plasma_host_sim.irq_pend = (g_plasma_host_sim.irq_pend & ~(1u << MS32_IRQ_SW)) |
                                         (value & (1u << MS32_IRQ_SW));
            break;
        case MS32_CSR_TIMECMP:
            g_plasma_host_sim.timecmp_cycles = (g_plasma_host_sim.timecmp_cycles & 0xFFFFFFFF00000000ULL) |
                                               (uint64_t)value;
            plasma_host_sim_advance_time(0u);
            break;
        case MS32_CSR_TIMECMPH:
            g_plasma_host_sim.timecmp_cycles = (g_plasma_host_sim.timecmp_cycles & 0x00000000FFFFFFFFULL) |
                                               ((uint64_t)value << 32);
            plasma_host_sim_advance_time(0u);
            break;
        case MS32_CSR_MPU_CFG:
            g_plasma_host_sim.mpu_cfg = (value & ~0xFu) | 8u;
            break;
        default: break;
    }
}

void plasma_arch_csr_set(uint16_t csr_addr, uint32_t mask) {
    plasma_arch_csr_write(csr_addr, plasma_arch_csr_read(csr_addr) | mask);
}

void plasma_arch_csr_clear(uint16_t csr_addr, uint32_t mask) {
    plasma_arch_csr_write(csr_addr, plasma_arch_csr_read(csr_addr) & ~mask);
}

uint32_t plasma_arch_irq_mask_to(uint8_t ceiling_prio) {
    uint32_t old_psw = g_plasma_host_sim.psw;
    uint32_t cur_thresh = (old_psw & MS32_PSW_PRIO_MASK) >> MS32_PSW_PRIO_SHIFT;
    if ((uint32_t)ceiling_prio > cur_thresh) {
        g_plasma_host_sim.psw = (old_psw & ~MS32_PSW_PRIO_MASK) |
                                (((uint32_t)ceiling_prio & 0xFu) << MS32_PSW_PRIO_SHIFT);
    }
    return old_psw;
}

void plasma_arch_irq_restore(uint32_t saved_psw) {
    g_plasma_host_sim.psw = saved_psw;
}

void plasma_arch_trigger_pendsv(void) {
    g_plasma_host_sim.irq_pend |= (1u << MS32_IRQ_SW);
}

void plasma_arch_clear_pendsv(void) {
    g_plasma_host_sim.irq_pend &= ~(1u << MS32_IRQ_SW);
}

uint64_t plasma_arch_time_get(void) {
    return g_plasma_host_sim.time_cycles;
}

void plasma_arch_timer_program_next(uint64_t next_tick) {
    plasma_arch_csr_write(MS32_CSR_TIMECMP, 0xFFFFFFFFu);
    plasma_arch_csr_write(MS32_CSR_TIMECMPH, (uint32_t)(next_tick >> 32));
    plasma_arch_csr_write(MS32_CSR_TIMECMP, (uint32_t)(next_tick & 0xFFFFFFFFu));
}

void plasma_arch_wfi(void) {
    g_plasma_host_sim.wfi_count++;
    if (((g_plasma_host_sim.irq_en & 1u) != 0u) &&
        (g_plasma_host_sim.timecmp_cycles > g_plasma_host_sim.time_cycles) &&
        (g_plasma_host_sim.timecmp_cycles < 0xFFFFFFFFFFFFFFFFULL)) {
        plasma_host_sim_advance_time(g_plasma_host_sim.timecmp_cycles - g_plasma_host_sim.time_cycles);
    }
}

void plasma_arch_mpu_write_region(uint8_t region_idx, uint32_t base_reg, uint32_t limit_reg) {
    uint8_t idx = (uint8_t)(region_idx & 7u);
    if ((g_plasma_host_sim.mpu_base[idx] & MS32_MPU_LOCK) == 0u) {
        g_plasma_host_sim.mpu_limit[idx] = limit_reg;
        g_plasma_host_sim.mpu_base[idx]  = base_reg;
    }
}

void plasma_arch_mpu_read_region(uint8_t region_idx, uint32_t *out_base, uint32_t *out_limit) {
    uint8_t idx = (uint8_t)(region_idx & 7u);
    if (out_base) { *out_base = g_plasma_host_sim.mpu_base[idx]; }
    if (out_limit) { *out_limit = g_plasma_host_sim.mpu_limit[idx]; }
}

void plasma_arch_mpu_inv(void) {
    g_plasma_host_sim.mpu_inv_count++;
}

uint32_t plasma_arch_clz32(uint32_t val) {
    uint32_t n = 0u;
    if (val == 0u) {
        return 32u;
    }
    while ((val & 0x80000000u) == 0u) {
        n++;
        val <<= 1;
    }
    return n;
}

uint32_t plasma_arch_amo_swap(volatile uint32_t *addr, uint32_t val) {
    uint32_t old = *addr;
    *addr = val;
    g_plasma_host_sim.lr_valid = false;
    return old;
}

uint32_t plasma_arch_amo_add(volatile uint32_t *addr, uint32_t val) {
    uint32_t old = *addr;
    *addr = old + val;
    g_plasma_host_sim.lr_valid = false;
    return old;
}

uint32_t plasma_arch_lr_w(volatile uint32_t *addr) {
    g_plasma_host_sim.lr_addr = addr;
    g_plasma_host_sim.lr_valid = true;
    return *addr;
}

uint32_t plasma_arch_sc_w(volatile uint32_t *addr, uint32_t val) {
    if (g_plasma_host_sim.lr_valid && (g_plasma_host_sim.lr_addr == addr)) {
        *addr = val;
        g_plasma_host_sim.lr_valid = false;
        return 0u;
    }
    g_plasma_host_sim.lr_valid = false;
    return 1u;
}

uint32_t plasma_arch_mmio_read32(uint32_t addr) {
    switch (addr) {
        case NUCLEUS_UART0_BASE + 0x04u: {
            if (g_plasma_host_sim.uart_rx_cnt == 0u) {
                return 0u;
            }
            uint8_t ch = g_plasma_host_sim.uart_rx_buf[g_plasma_host_sim.uart_rx_tail];
            g_plasma_host_sim.uart_rx_tail = (g_plasma_host_sim.uart_rx_tail + 1u) % 64u;
            g_plasma_host_sim.uart_rx_cnt--;
            if (g_plasma_host_sim.uart_rx_cnt == 0u) {
                g_plasma_host_sim.uart_status &= ~UART_STS_RX_VALID;
                g_plasma_host_sim.irq_pend &= ~(1u << MS32_IRQ_UART0);
            }
            return (uint32_t)ch;
        }
        case NUCLEUS_UART0_BASE + 0x08u: return g_plasma_host_sim.uart_status;
        case NUCLEUS_UART0_BASE + 0x0Cu: return g_plasma_host_sim.uart_baud_div;
        case NUCLEUS_UART0_BASE + 0x10u: return g_plasma_host_sim.uart_irq_ctrl;

        case NUCLEUS_GPIO_BASE + 0x00u:  return g_plasma_host_sim.gpio_in;
        case NUCLEUS_GPIO_BASE + 0x04u:  return g_plasma_host_sim.gpio_out;
        case NUCLEUS_GPIO_BASE + 0x08u:  return g_plasma_host_sim.gpio_dir;
        case NUCLEUS_GPIO_BASE + 0x0Cu:  return g_plasma_host_sim.gpio_irq_rise;
        case NUCLEUS_GPIO_BASE + 0x10u:  return g_plasma_host_sim.gpio_irq_pend;

        case NUCLEUS_SPI0_BASE + 0x00u:  return g_plasma_host_sim.spi_ctrl;
        case NUCLEUS_SPI0_BASE + 0x04u:  return SPI_STS_IDLE | SPI_STS_RX_VALID;
        case NUCLEUS_SPI0_BASE + 0x0Cu:  return (uint32_t)g_plasma_host_sim.spi_rx_byte;
        case NUCLEUS_SPI0_BASE + 0x10u:  return g_plasma_host_sim.spi_clk_div;
        case NUCLEUS_SPI0_BASE + 0x14u:  return g_plasma_host_sim.spi_cs_mask;

        case NUCLEUS_I2C0_BASE + 0x00u:  return g_plasma_host_sim.i2c_ctrl;
        case NUCLEUS_I2C0_BASE + 0x04u:  return g_plasma_host_sim.i2c_status;
        case NUCLEUS_I2C0_BASE + 0x08u:  return g_plasma_host_sim.i2c_data;
        case NUCLEUS_I2C0_BASE + 0x0Cu:  return g_plasma_host_sim.i2c_clk_div;

        case NUCLEUS_WDT_BASE + 0x00u:   return g_plasma_host_sim.wdt_load;
        case NUCLEUS_WDT_BASE + 0x04u:   return g_plasma_host_sim.wdt_count;
        case NUCLEUS_WDT_BASE + 0x08u:   return g_plasma_host_sim.wdt_ctrl;
        case NUCLEUS_WDT_BASE + 0x10u:   return g_plasma_host_sim.wdt_status;
        case NUCLEUS_WDT_BASE + 0x14u:   return g_plasma_host_sim.wdt_window;

        case NUCLEUS_PWM_BASE + 0x00u:   return g_plasma_host_sim.tim_ctrl;
        case NUCLEUS_PWM_BASE + 0x04u:   return g_plasma_host_sim.tim_psc;
        case NUCLEUS_PWM_BASE + 0x0Cu:   return g_plasma_host_sim.tim_arr;
        case NUCLEUS_PWM_BASE + 0x14u:   return g_plasma_host_sim.tim_ccr[0];
        case NUCLEUS_PWM_BASE + 0x18u:   return g_plasma_host_sim.tim_ccr[1];
        case NUCLEUS_PWM_BASE + 0x1Cu:   return g_plasma_host_sim.tim_ccr[2];
        case NUCLEUS_PWM_BASE + 0x20u:   return g_plasma_host_sim.tim_ccr[3];

        case NUCLEUS_CRC_TRNG_BASE + 0x00u: return g_plasma_host_sim.crc_state;
        case NUCLEUS_CRC_TRNG_BASE + 0x0Cu: return ~g_plasma_host_sim.crc_state;
        case NUCLEUS_CRC_TRNG_BASE + 0x14u: {
            uint32_t x = g_plasma_host_sim.rng_seed;
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            g_plasma_host_sim.rng_seed = x;
            return x;
        }
        case NUCLEUS_CRC_TRNG_BASE + 0x18u: return g_plasma_host_sim.crc_byte_cnt;

        case NUCLEUS_HIL_BASE + 0x04u: {
            if (g_plasma_host_sim.hil_rx_cnt == 0u) {
                return 0u;
            }
            uint32_t w = g_plasma_host_sim.hil_rx_fifo[g_plasma_host_sim.hil_rx_tail];
            g_plasma_host_sim.hil_rx_tail = (g_plasma_host_sim.hil_rx_tail + 1u) % PLASMA_HOST_HIL_FIFO_CAP;
            g_plasma_host_sim.hil_rx_cnt--;
            if (g_plasma_host_sim.hil_rx_cnt == 0u) {
                g_plasma_host_sim.hil_status &= ~HIL_STS_RX_VALID;
                g_plasma_host_sim.irq_pend &= ~(1u << MS32_IRQ_HIL_LINK);
            }
            return w;
        }
        case NUCLEUS_HIL_BASE + 0x08u:   return g_plasma_host_sim.hil_status;
        case NUCLEUS_HIL_BASE + 0x0Cu:   return g_plasma_host_sim.hil_ctrl;

        case NUCLEUS_DMA0_BASE + 0x10u:  return g_plasma_host_sim.dma_status;

        case NUCLEUS_SYSCTRL_BASE + 0x00u: return g_plasma_host_sim.board_id;
        case NUCLEUS_SYSCTRL_BASE + 0x04u: return g_plasma_host_sim.clk_freq_hz;
        case NUCLEUS_SYSCTRL_BASE + 0x08u: return g_plasma_host_sim.reset_cause;
        case NUCLEUS_SYSCTRL_BASE + 0x10u: return g_plasma_host_sim.soc_capability;
        case NUCLEUS_SYSCTRL_BASE + 0x14u: return g_plasma_host_sim.uptime_us;
        case NUCLEUS_SYSCTRL_BASE + 0x18u: return g_plasma_host_sim.sysctrl_scratch;
        default: return 0u;
    }
}

void plasma_arch_mmio_write32(uint32_t addr, uint32_t val) {
    switch (addr) {
        case NUCLEUS_UART0_BASE + 0x00u:
            if (g_plasma_host_sim.uart_tx_len + 1u < PLASMA_HOST_UART_RING_CAP) {
                g_plasma_host_sim.uart_tx_buf[g_plasma_host_sim.uart_tx_len++] = (char)(val & 0xFFu);
                g_plasma_host_sim.uart_tx_buf[g_plasma_host_sim.uart_tx_len] = '\0';
            }
            if ((g_plasma_host_sim.uart_irq_ctrl & UART_CTRL_LOOPBACK_EN) != 0u) {
                plasma_host_sim_inject_uart_rx((uint8_t)(val & 0xFFu));
            }
            break;
        case NUCLEUS_UART0_BASE + 0x08u:
            if ((val & UART_STS_RX_OVERRUN) != 0u) {
                g_plasma_host_sim.uart_status &= ~UART_STS_RX_OVERRUN;
            }
            break;
        case NUCLEUS_UART0_BASE + 0x0Cu: g_plasma_host_sim.uart_baud_div = (val == 0u) ? 1u : (val & 0xFFFFu); break;
        case NUCLEUS_UART0_BASE + 0x10u: g_plasma_host_sim.uart_irq_ctrl = val & 7u; break;

        case NUCLEUS_GPIO_BASE + 0x04u:  g_plasma_host_sim.gpio_out = val; break;
        case NUCLEUS_GPIO_BASE + 0x08u:  g_plasma_host_sim.gpio_dir = val; break;
        case NUCLEUS_GPIO_BASE + 0x0Cu:  g_plasma_host_sim.gpio_irq_rise = val; break;
        case NUCLEUS_GPIO_BASE + 0x10u:  g_plasma_host_sim.gpio_irq_pend &= ~val; break;

        case NUCLEUS_SPI0_BASE + 0x00u:  g_plasma_host_sim.spi_ctrl = val; break;
        case NUCLEUS_SPI0_BASE + 0x08u:  host_spi_tx_byte((uint8_t)(val & 0xFFu)); break;
        case NUCLEUS_SPI0_BASE + 0x10u:  g_plasma_host_sim.spi_clk_div = val & 0xFFFFu; break;
        case NUCLEUS_SPI0_BASE + 0x14u:
            g_plasma_host_sim.spi_cs_mask = val & 0xFu;
            if (g_plasma_host_sim.spi_cs_mask == 0u) {
                host_spi_cs_reset();
            }
            break;

        case NUCLEUS_I2C0_BASE + 0x00u:
            g_plasma_host_sim.i2c_ctrl = val;
            if ((val & I2C_CMD_START) != 0u) {
                g_plasma_host_sim.i2c_phase = 0u;
            }
            if ((val & I2C_CMD_WRITE) != 0u) {
                uint8_t d = (uint8_t)(g_plasma_host_sim.i2c_data & 0xFFu);
                if (g_plasma_host_sim.i2c_phase == 0u) {
                    uint8_t a7 = d >> 1;
                    g_plasma_host_sim.i2c_phase = 1u;
                    if (a7 == g_plasma_host_sim.i2c_target_addr) {
                        g_plasma_host_sim.i2c_status = I2C_STS_DONE; /* ACK */
                    } else {
                        g_plasma_host_sim.i2c_status = I2C_STS_DONE | I2C_STS_RX_NACK;
                    }
                } else if (g_plasma_host_sim.i2c_phase == 1u) {
                    g_plasma_host_sim.i2c_target_reg = d;
                    g_plasma_host_sim.i2c_phase = 2u;
                    g_plasma_host_sim.i2c_status = I2C_STS_DONE;
                } else {
                    g_plasma_host_sim.i2c_regs[g_plasma_host_sim.i2c_target_reg] = d;
                    g_plasma_host_sim.i2c_status = I2C_STS_DONE;
                }
            } else if ((val & I2C_CMD_READ) != 0u) {
                g_plasma_host_sim.i2c_data = (uint32_t)g_plasma_host_sim.i2c_regs[g_plasma_host_sim.i2c_target_reg];
                g_plasma_host_sim.i2c_status = I2C_STS_DONE;
            } else if ((val & I2C_CMD_STOP) != 0u) {
                g_plasma_host_sim.i2c_phase = 0u;
                g_plasma_host_sim.i2c_status = I2C_STS_DONE;
            }
            break;
        case NUCLEUS_I2C0_BASE + 0x04u:
            g_plasma_host_sim.i2c_status &= ~(val & I2C_STS_DONE);
            break;
        case NUCLEUS_I2C0_BASE + 0x08u:  g_plasma_host_sim.i2c_data = val & 0xFFu; break;
        case NUCLEUS_I2C0_BASE + 0x0Cu:  g_plasma_host_sim.i2c_clk_div = (val == 0u) ? 1u : (val & 0xFFFFu); break;

        case NUCLEUS_WDT_BASE + 0x0Cu:
            if (val == WDT_KEY_UNLOCK) {
                g_plasma_host_sim.wdt_unlocked = true;
                g_plasma_host_sim.wdt_status |= (1u << 4);
            } else if (val == WDT_KEY_FEED) {
                if (((g_plasma_host_sim.wdt_ctrl & WDT_CTRL_WINDOW_EN) != 0u) &&
                    (g_plasma_host_sim.wdt_count > g_plasma_host_sim.wdt_window)) {
                    g_plasma_host_sim.wdt_status |= WDT_STS_WINDOW_FAULT;
                } else {
                    g_plasma_host_sim.wdt_count = g_plasma_host_sim.wdt_load;
                    g_plasma_host_sim.wdt_kicks++;
                }
            }
            break;
        case NUCLEUS_WDT_BASE + 0x00u:
            if (g_plasma_host_sim.wdt_unlocked && ((g_plasma_host_sim.wdt_status & WDT_STS_LOCKED) == 0u)) {
                g_plasma_host_sim.wdt_load = val;
                g_plasma_host_sim.wdt_count = val;
                g_plasma_host_sim.wdt_unlocked = false;
            }
            break;
        case NUCLEUS_WDT_BASE + 0x14u:
            if (g_plasma_host_sim.wdt_unlocked && ((g_plasma_host_sim.wdt_status & WDT_STS_LOCKED) == 0u)) {
                g_plasma_host_sim.wdt_window = val;
                g_plasma_host_sim.wdt_unlocked = false;
            }
            break;
        case NUCLEUS_WDT_BASE + 0x08u:
            if (g_plasma_host_sim.wdt_unlocked && ((g_plasma_host_sim.wdt_status & WDT_STS_LOCKED) == 0u)) {
                g_plasma_host_sim.wdt_ctrl = val;
                if ((val & WDT_CTRL_LOCK) != 0u) {
                    g_plasma_host_sim.wdt_status |= WDT_STS_LOCKED;
                }
                g_plasma_host_sim.wdt_unlocked = false;
            }
            break;
        case NUCLEUS_WDT_BASE + 0x10u:
            g_plasma_host_sim.wdt_status &= ~(val & (WDT_STS_PREWARN_PEND | WDT_STS_WINDOW_FAULT));
            if ((g_plasma_host_sim.wdt_status & WDT_STS_PREWARN_PEND) == 0u) {
                g_plasma_host_sim.irq_pend &= ~(1u << NUCLEUS_IRQ_WDT);
            }
            break;

        case NUCLEUS_PWM_BASE + 0x00u:   g_plasma_host_sim.tim_ctrl = val; break;
        case NUCLEUS_PWM_BASE + 0x04u:   g_plasma_host_sim.tim_psc = val & 0xFFFFu; break;
        case NUCLEUS_PWM_BASE + 0x0Cu:   g_plasma_host_sim.tim_arr = (val == 0u) ? 1u : val; break;
        case NUCLEUS_PWM_BASE + 0x14u:   g_plasma_host_sim.tim_ccr[0] = val; break;
        case NUCLEUS_PWM_BASE + 0x18u:   g_plasma_host_sim.tim_ccr[1] = val; break;
        case NUCLEUS_PWM_BASE + 0x1Cu:   g_plasma_host_sim.tim_ccr[2] = val; break;
        case NUCLEUS_PWM_BASE + 0x20u:   g_plasma_host_sim.tim_ccr[3] = val; break;

        case NUCLEUS_CRC_TRNG_BASE + 0x00u:
            g_plasma_host_sim.crc_state = val;
            g_plasma_host_sim.crc_byte_cnt = 0u;
            break;
        case NUCLEUS_CRC_TRNG_BASE + 0x04u:
            g_plasma_host_sim.crc_state = host_crc32_step_byte(g_plasma_host_sim.crc_state, (uint8_t)(val & 0xFFu));
            g_plasma_host_sim.crc_state = host_crc32_step_byte(g_plasma_host_sim.crc_state, (uint8_t)((val >> 8) & 0xFFu));
            g_plasma_host_sim.crc_state = host_crc32_step_byte(g_plasma_host_sim.crc_state, (uint8_t)((val >> 16) & 0xFFu));
            g_plasma_host_sim.crc_state = host_crc32_step_byte(g_plasma_host_sim.crc_state, (uint8_t)((val >> 24) & 0xFFu));
            g_plasma_host_sim.crc_byte_cnt += 4u;
            break;
        case NUCLEUS_CRC_TRNG_BASE + 0x08u:
            g_plasma_host_sim.crc_state = host_crc32_step_byte(g_plasma_host_sim.crc_state, (uint8_t)(val & 0xFFu));
            g_plasma_host_sim.crc_byte_cnt += 1u;
            break;

        case NUCLEUS_HIL_BASE + 0x00u:
            if ((g_plasma_host_sim.hil_ctrl & HIL_CTRL_LOOPBACK) != 0u) {
                plasma_host_sim_inject_hil_word(val);
            } else if (g_plasma_host_sim.hil_tx_cnt < PLASMA_HOST_HIL_FIFO_CAP) {
                g_plasma_host_sim.hil_tx_fifo[g_plasma_host_sim.hil_tx_cnt++] = val;
            }
            break;
        case NUCLEUS_HIL_BASE + 0x08u:
            if ((val & HIL_STS_RX_OVERRUN) != 0u) {
                g_plasma_host_sim.hil_status &= ~HIL_STS_RX_OVERRUN;
            }
            break;
        case NUCLEUS_HIL_BASE + 0x0Cu:   g_plasma_host_sim.hil_ctrl = val; break;

        case NUCLEUS_DMA0_BASE + 0x00u:  g_plasma_host_sim.dma_src = val; break;
        case NUCLEUS_DMA0_BASE + 0x04u:  g_plasma_host_sim.dma_dst = val; break;
        case NUCLEUS_DMA0_BASE + 0x08u:  g_plasma_host_sim.dma_len = val; break;
        case NUCLEUS_DMA0_BASE + 0x0Cu:
            g_plasma_host_sim.dma_ctrl = val;
            if ((val & DMA_CTRL_START) != 0u) {
                g_plasma_host_sim.dma_status |= DMA_STS_DONE;
                if ((val & DMA_CTRL_IRQ_EN) != 0u) {
                    g_plasma_host_sim.irq_pend |= (1u << MS32_IRQ_DMA0);
                }
            }
            break;
        case NUCLEUS_DMA0_BASE + 0x10u:
            g_plasma_host_sim.dma_status &= ~(val & (DMA_STS_DONE | DMA_STS_ERR));
            g_plasma_host_sim.irq_pend &= ~(1u << MS32_IRQ_DMA0);
            break;

        case NUCLEUS_SYSCTRL_BASE + 0x08u:
            if ((val & 1u) != 0u) {
                g_plasma_host_sim.reset_cause = 0u;
            }
            break;
        case NUCLEUS_SYSCTRL_BASE + 0x0Cu:
            if (val == SYSCTRL_SOFT_RESET_MAGIC) {
                g_plasma_host_sim.soft_reset_count++;
                g_plasma_host_sim.reset_cause = 1u;
            }
            break;
        case NUCLEUS_SYSCTRL_BASE + 0x18u: g_plasma_host_sim.sysctrl_scratch = val; break;
        default: break;
    }
}

void plasma_arch_init_task(plasma_tcb_t *tcb, void (*entry)(void *), void *arg,
                           uint32_t user_stack_top, uint32_t kernel_stack_top, uint32_t flags) {
    (void)arg;
    tcb->kstack_top = kernel_stack_top & ~0xFu;
    tcb->kstack_sp  = (tcb->kstack_top >= MS32_CTX_FRAME_SIZE) ? (tcb->kstack_top - MS32_CTX_FRAME_SIZE) : 0u;
    tcb->entry_addr = (uint32_t)(uintptr_t)entry;
    tcb->usp_init   = user_stack_top & ~0xFu;
    tcb->flags      = flags;
}

#endif /* PLASMA_HOST_SIM */
