/*
 * Plasma RTOS — Interactive Diagnostic & Telemetry Shell (`psh`)
 * Commands: help, ver, ps, mpu, timers, health, crc, trng, hil, flash, reboot
 * SPDX-License-Identifier: Apache-2.0
 */
#include "plasma_shell.h"
#include "plasma_kernel.h"
#include "plasma_mpu.h"
#include "plasma_timer.h"
#include "plasma_health.h"
#include "plasma_drivers.h"
#include "plasma_flash_kv.h"
#include "plasma_arch.h"
#include <string.h>

static char     g_shell_line[PLASMA_SHELL_MAX_LINE];
static uint32_t g_shell_len = 0u;

static void shell_put_u32(uint32_t val) {
    char buf[12];
    int idx = 0;
    if (val == 0u) {
        plasma_uart_putc('0');
        return;
    }
    while ((val > 0u) && (idx < 11)) {
        buf[idx++] = (char)('0' + (val % 10u));
        val /= 10u;
    }
    while (idx > 0) {
        plasma_uart_putc(buf[--idx]);
    }
}

static void shell_put_hex32(uint32_t val) {
    static const char hex[] = "0123456789ABCDEF";
    int shift;
    plasma_uart_puts("0x");
    for (shift = 28; shift >= 0; shift -= 4) {
        plasma_uart_putc(hex[(val >> (uint32_t)shift) & 0xFu]);
    }
}

void plasma_shell_init(void) {
    g_shell_len = 0u;
    g_shell_line[0] = '\0';
    plasma_uart_puts("\n[psh] Plasma RTOS v" PLASMA_VERSION_STR " Diagnostic Shell\npsh> ");
}

plasma_status_t plasma_shell_exec_line(const char *cmd_line) {
    if (cmd_line == NULL) {
        return PLASMA_ERR_INVAL;
    }
    while (*cmd_line == ' ') {
        cmd_line++;
    }
    if (*cmd_line == '\0') {
        return PLASMA_OK;
    }

    if (strcmp(cmd_line, "help") == 0) {
        plasma_uart_puts("Commands: help ver ps mpu timers health crc trng hil flash reboot\n");
    } else if (strcmp(cmd_line, "ver") == 0) {
        plasma_soc_caps_t caps;
        plasma_soc_discover(&caps);
        plasma_uart_puts("Plasma RTOS " PLASMA_VERSION_STR " | Board=");
        shell_put_u32(caps.board_id);
        plasma_uart_puts(" | CLK=");
        shell_put_u32(caps.clk_freq_hz / 1000000u);
        plasma_uart_puts("MHz | TCM=");
        shell_put_u32(caps.tcm_kb);
        plasma_uart_puts("KB\n");
    } else if (strcmp(cmd_line, "ps") == 0) {
        plasma_sched_stats_t st = plasma_sched_get_stats();
        uint32_t i;
        plasma_uart_puts("Ticks=");
        shell_put_u32((uint32_t)st.total_ticks);
        plasma_uart_puts(" CtxSw=");
        shell_put_u32(st.context_switches);
        plasma_uart_puts(" Active=");
        shell_put_u32(st.active_tasks);
        plasma_uart_puts(" Bitmap=");
        shell_put_hex32(st.ready_bitmap);
        plasma_uart_putc('\n');
        for (i = 0u; i < PLASMA_MAX_TASKS; i++) {
            plasma_tcb_t *t = plasma_get_tcb_by_id(i);
            if ((t != NULL) && (t->state != PLASMA_TASK_FREE)) {
                plasma_uart_puts("  T");
                shell_put_u32(t->task_id);
                plasma_uart_puts(" prio=");
                shell_put_u32(t->priority);
                plasma_uart_puts(" state=");
                shell_put_u32(t->state);
                plasma_uart_puts(" faults=");
                shell_put_u32(t->fault_count);
                plasma_uart_putc('\n');
            }
        }
    } else if (strcmp(cmd_line, "mpu") == 0) {
        plasma_mpu_fault_info_t info = plasma_mpu_get_fault_info();
        plasma_uart_puts("MPU Faults=");
        shell_put_u32(info.total_faults);
        plasma_uart_puts(" LastAddr=");
        shell_put_hex32(info.last_fault_addr);
        plasma_uart_puts(" Region=");
        shell_put_u32(info.last_fault_region);
        plasma_uart_putc('\n');
    } else if (strcmp(cmd_line, "timers") == 0) {
        plasma_uart_puts("Active SW Timers=");
        shell_put_u32(plasma_timer_active_count());
        plasma_uart_putc('\n');
    } else if (strcmp(cmd_line, "health") == 0) {
        plasma_blackbox_record_t rec;
        plasma_health_read_blackbox(&rec);
        plasma_uart_puts("ResetCause=");
        shell_put_u32(rec.reset_cause);
        plasma_uart_puts(" Scratch=");
        shell_put_hex32(rec.scratch_code);
        plasma_uart_putc('\n');
    } else if (strcmp(cmd_line, "crc") == 0) {
        uint32_t c = plasma_crc32_compute("123456789", 9u);
        plasma_uart_puts("IEEE CRC32(\"123456789\")=");
        shell_put_hex32(c);
        plasma_uart_putc('\n');
    } else if (strcmp(cmd_line, "trng") == 0) {
        plasma_uart_puts("TRNG=");
        shell_put_hex32(plasma_trng_u32());
        plasma_uart_putc('\n');
    } else if (strcmp(cmd_line, "hil") == 0) {
        plasma_uart_puts("HIL_STATUS=");
        shell_put_hex32(plasma_arch_mmio_read32(NUCLEUS_HIL_BASE + 0x08u));
        plasma_uart_putc('\n');
    } else if (strcmp(cmd_line, "flash") == 0) {
        plasma_uart_puts("JEDEC_ID=");
        shell_put_hex32(plasma_spi_flash_read_jedec_id());
        plasma_uart_putc('\n');
    } else if (strcmp(cmd_line, "reboot") == 0) {
        plasma_uart_puts("Triggering SYSCTRL soft reset...\n");
        plasma_arch_mmio_write32(NUCLEUS_SYSCTRL_BASE + 0x0Cu, SYSCTRL_SOFT_RESET_MAGIC);
    } else {
        plasma_uart_puts("Unknown command: ");
        plasma_uart_puts(cmd_line);
        plasma_uart_putc('\n');
        return PLASMA_ERR_INVAL;
    }
    return PLASMA_OK;
}

bool plasma_shell_poll_rx(void) {
    uint8_t ch;
    bool executed = false;
    while (plasma_uart_read_buffered(&ch) == 0) {
        if ((ch == '\n') || (ch == '\r')) {
            g_shell_line[g_shell_len] = '\0';
            plasma_uart_putc('\n');
            (void)plasma_shell_exec_line(g_shell_line);
            g_shell_len = 0u;
            plasma_uart_puts("psh> ");
            executed = true;
        } else if ((ch == 8u) || (ch == 127u)) {
            if (g_shell_len > 0u) {
                g_shell_len--;
            }
        } else if ((g_shell_len + 1u) < PLASMA_SHELL_MAX_LINE) {
            g_shell_line[g_shell_len++] = (char)ch;
        }
    }
    return executed;
}
