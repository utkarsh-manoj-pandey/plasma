/*
 * Plasma RTOS — Windowed Watchdog (WDT, IRQ8) & 4-Channel PWM Driver (IRQ9)
 * SPDX-License-Identifier: Apache-2.0
 */
#include "plasma_drivers.h"
#include "plasma_arch.h"

static volatile uint32_t g_wdt_prewarn_events = 0u;

void plasma_wdt_start(uint32_t timeout_ms, uint32_t window_ms, bool lock) {
    uint32_t clk = plasma_arch_mmio_read32(NUCLEUS_SYSCTRL_BASE + 0x04u);
    uint32_t cycles_per_ms = (clk != 0u) ? (clk / 1000u) : (PLASMA_DEFAULT_CLK_HZ / 1000u);
    uint32_t load_cycles = timeout_ms * cycles_per_ms;
    uint32_t win_cycles = window_ms * cycles_per_ms;
    uint32_t ctrl = WDT_CTRL_EN | WDT_CTRL_RST_EN | WDT_CTRL_PREWARN_IRQ_EN;

    if (load_cycles == 0u) {
        load_cycles = 1u;
    }
    if (win_cycles > 0u) {
        ctrl |= WDT_CTRL_WINDOW_EN;
    }
    if (lock) {
        ctrl |= WDT_CTRL_LOCK;
    }

    plasma_arch_mmio_write32(NUCLEUS_WDT_BASE + 0x0Cu, WDT_KEY_UNLOCK);
    plasma_arch_mmio_write32(NUCLEUS_WDT_BASE + 0x00u, load_cycles);
    plasma_arch_mmio_write32(NUCLEUS_WDT_BASE + 0x0Cu, WDT_KEY_UNLOCK);
    plasma_arch_mmio_write32(NUCLEUS_WDT_BASE + 0x14u, win_cycles);
    plasma_arch_mmio_write32(NUCLEUS_WDT_BASE + 0x10u, WDT_STS_PREWARN_PEND | WDT_STS_WINDOW_FAULT);
    plasma_arch_mmio_write32(NUCLEUS_WDT_BASE + 0x0Cu, WDT_KEY_UNLOCK);
    plasma_arch_mmio_write32(NUCLEUS_WDT_BASE + 0x08u, ctrl);
}

void plasma_wdt_feed(void) {
    plasma_arch_mmio_write32(NUCLEUS_WDT_BASE + 0x0Cu, WDT_KEY_FEED);
}

void plasma_wdt_prewarn_isr(void) {
    g_wdt_prewarn_events++;
    plasma_arch_mmio_write32(NUCLEUS_WDT_BASE + 0x10u, WDT_STS_PREWARN_PEND);
    plasma_wdt_feed();
}

void plasma_pwm_configure(uint16_t prescaler, uint32_t period_arr, bool center_aligned) {
    uint32_t ctrl = (plasma_arch_mmio_read32(NUCLEUS_PWM_BASE + 0x00u) & 0x0FF0u) |
                    TIM_CTRL_EN | TIM_CTRL_AUTO_RELOAD;
    if (center_aligned) {
        ctrl |= TIM_CTRL_CENTER_MODE;
    }
    plasma_arch_mmio_write32(NUCLEUS_PWM_BASE + 0x00u, 0u);
    plasma_arch_mmio_write32(NUCLEUS_PWM_BASE + 0x04u, (uint32_t)prescaler);
    plasma_arch_mmio_write32(NUCLEUS_PWM_BASE + 0x0Cu, (period_arr == 0u) ? 1u : period_arr);
    plasma_arch_mmio_write32(NUCLEUS_PWM_BASE + 0x00u, ctrl);
}

void plasma_pwm_set_duty(uint8_t channel, uint32_t duty_ccr, bool enable, bool active_low) {
    uint32_t ch = (uint32_t)(channel & 3u);
    uint32_t ctrl = plasma_arch_mmio_read32(NUCLEUS_PWM_BASE + 0x00u);

    plasma_arch_mmio_write32(NUCLEUS_PWM_BASE + 0x14u + (ch * 4u), duty_ccr);
    if (enable) {
        ctrl |= TIM_CTRL_CH_EN(ch);
    } else {
        ctrl &= ~TIM_CTRL_CH_EN(ch);
    }
    if (active_low) {
        ctrl |= TIM_CTRL_CH_POL(ch);
    } else {
        ctrl &= ~TIM_CTRL_CH_POL(ch);
    }
    plasma_arch_mmio_write32(NUCLEUS_PWM_BASE + 0x00u, ctrl);
}
