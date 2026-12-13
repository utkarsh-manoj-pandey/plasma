/*
 * Plasma RTOS — Host-Simulated MS32 + Nucleus SoC Hardware Abstraction Layer
 * Models CSRs, 8-Region MPU, 64-bit CLIC/TIMECMP, UART0, GPIO, SPI0 + NOR Flash,
 * I2C0 slave responder, DMA0, WDT, PWM, CRC_TRNG, HIL_LINK, and SYSCTRL.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_HOST_HAL_H
#define PLASMA_HOST_HAL_H

#include "../ms32/include/ms32_csr.h"
#include "../ms32/include/ms32_abi.h"
#include "../ms32/include/nucleus_mmap.h"

#define PLASMA_HOST_UART_RING_CAP 8192u
#define PLASMA_HOST_HIL_FIFO_CAP  16u
#define PLASMA_HOST_FLASH_SIZE    (16u * 1024u) /* Window backing offsets 0x400000..0x403FFF */

typedef struct plasma_host_sim_state {
    uint32_t psw;
    uint32_t epsw;
    uint32_t epc;
    uint32_t ecause;
    uint32_t etval;
    uint32_t vtbase;
    uint32_t ksp;
    uint32_t usp;
    uint32_t irq_en;
    uint32_t irq_pend;
    uint32_t irq_prio[4];
    uint64_t time_cycles;
    uint64_t cycle_cnt;
    uint64_t instret_cnt;
    uint64_t timecmp_cycles;
    uint32_t mpu_cfg;
    uint32_t mpu_base[8];
    uint32_t mpu_limit[8];
    uint32_t wfi_count;
    uint32_t mpu_inv_count;

    /* Nucleus SoC MMIO Peripheral Models */
    uint32_t board_id;
    uint32_t clk_freq_hz;
    uint32_t reset_cause;
    uint32_t soc_capability;
    uint32_t uptime_us;
    uint32_t sysctrl_scratch;
    uint32_t soft_reset_count;

    uint32_t uart_baud_div;
    uint32_t uart_irq_ctrl;
    uint32_t uart_status;
    char     uart_tx_buf[PLASMA_HOST_UART_RING_CAP];
    uint32_t uart_tx_len;
    uint8_t  uart_rx_buf[64];
    uint32_t uart_rx_head;
    uint32_t uart_rx_tail;
    uint32_t uart_rx_cnt;

    uint32_t gpio_in;
    uint32_t gpio_out;
    uint32_t gpio_dir;
    uint32_t gpio_irq_rise;
    uint32_t gpio_irq_pend;

    /* SPI0 + Simulated Winbond W25Q64 NOR Flash */
    uint32_t spi_ctrl;
    uint32_t spi_clk_div;
    uint32_t spi_cs_mask;
    uint8_t  spi_rx_byte;
    uint8_t  spi_cmd_buf[8];
    uint32_t spi_cmd_len;
    uint8_t  spi_active_cmd;
    uint32_t spi_cur_addr;
    bool     spi_wren;
    uint8_t  flash_mem[PLASMA_HOST_FLASH_SIZE];

    /* I2C0 Master + Simulated Target Device @ 0x50 */
    uint32_t i2c_ctrl;
    uint32_t i2c_status;
    uint32_t i2c_data;
    uint32_t i2c_clk_div;
    uint8_t  i2c_target_addr;
    uint8_t  i2c_target_reg;
    uint8_t  i2c_phase;
    uint8_t  i2c_regs[256];

    uint32_t wdt_load;
    uint32_t wdt_count;
    uint32_t wdt_ctrl;
    uint32_t wdt_status;
    uint32_t wdt_window;
    bool     wdt_unlocked;
    uint32_t wdt_kicks;

    uint32_t tim_ctrl;
    uint32_t tim_psc;
    uint32_t tim_arr;
    uint32_t tim_ccr[4];

    uint32_t crc_state;
    uint32_t crc_byte_cnt;
    uint32_t rng_seed;

    uint32_t hil_ctrl;
    uint32_t hil_status;
    uint32_t hil_tx_fifo[PLASMA_HOST_HIL_FIFO_CAP];
    uint32_t hil_tx_cnt;
    uint32_t hil_rx_fifo[PLASMA_HOST_HIL_FIFO_CAP];
    uint32_t hil_rx_head;
    uint32_t hil_rx_tail;
    uint32_t hil_rx_cnt;

    uint32_t dma_src;
    uint32_t dma_dst;
    uint32_t dma_len;
    uint32_t dma_ctrl;
    uint32_t dma_status;

    volatile uint32_t *lr_addr;
    bool               lr_valid;
} plasma_host_sim_state_t;

extern plasma_host_sim_state_t g_plasma_host_sim;

void plasma_host_sim_reset(uint32_t board_id, uint32_t clk_hz, uint32_t tcm_kb, bool has_fpu);
void plasma_host_sim_advance_time(uint64_t delta_cycles);
void plasma_host_sim_inject_hil_word(uint32_t word);
void plasma_host_sim_inject_uart_rx(uint8_t ch);
void plasma_host_sim_inject_uart_str(const char *s);
void plasma_host_sim_trigger_wdt_reset_preserve_scratch(void);

#endif /* PLASMA_HOST_HAL_H */
