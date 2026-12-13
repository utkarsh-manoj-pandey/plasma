/*
 * Plasma RTOS — Comprehensive Native C99 Kernel, MPU, Sync, Pool & Driver Test Suite
 * Compiled with: gcc -std=c99 -Wall -Wextra -Werror -fsanitize=address,undefined -DPLASMA_HOST_SIM
 * SPDX-License-Identifier: Apache-2.0
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../include/plasma_arch.h"
#include "../../include/plasma_kernel.h"
#include "../../include/plasma_mpu.h"
#include "../../include/plasma_sync.h"
#include "../../include/plasma_mem.h"
#include "../../include/plasma_drivers.h"
#include "../../include/plasma_timer.h"
#include "../../include/plasma_event.h"
#include "../../include/plasma_health.h"
#include "../../include/plasma_diag.h"
#include "../../include/plasma_flash_kv.h"
#include "../../include/plasma_bus_drv.h"
#include "../../include/plasma_shell.h"

static uint8_t g_kstack_a[512];
static uint8_t g_kstack_b[512];
static uint8_t g_kstack_c[512];

static void dummy_task_a(void *arg) { (void)arg; }
static void dummy_task_b(void *arg) { (void)arg; }
static void dummy_task_c(void *arg) { (void)arg; }

static void test_o1_clz_scheduler_round_robin_and_tickless_wfi(void) {
    plasma_tcb_t *ta = NULL, *tb = NULL, *tc = NULL;
    plasma_tcb_t *first, *second, *third, *idle;
    uint64_t next_cycle;

    plasma_host_sim_reset(0u, 50000000u, 96u, false);
    assert(plasma_kernel_init(1000u) == PLASMA_OK);

    assert(plasma_highest_prio(0u) == -1);
    assert(plasma_highest_prio(0x80000001u) == 31);
    assert(plasma_highest_prio(0x00080000u) == 19);

    assert(plasma_task_create(&ta, dummy_task_a, (void *)0x11, 10u,
                              0x10004000u, 512u, (uint32_t)(uintptr_t)(g_kstack_a + 512u), 0u) == PLASMA_OK);
    assert(plasma_task_create(&tb, dummy_task_b, (void *)0x22, 10u,
                              0x10004200u, 512u, (uint32_t)(uintptr_t)(g_kstack_b + 512u), 0u) == PLASMA_OK);
    assert(plasma_task_create(&tc, dummy_task_c, (void *)0x33, 20u,
                              0x10004400u, 512u, (uint32_t)(uintptr_t)(g_kstack_c + 512u), 0u) == PLASMA_OK);

    /* Highest priority task (tc @ prio 20) runs first */
    first = plasma_sched_start_selection();
    assert(first == tc);
    assert(first->state == PLASMA_TASK_RUNNING);

    /* Put tc to sleep for 3 ticks -> scheduler rotates ta and tb at prio 10 */
    plasma_sleep_ticks(3u);
    second = plasma_sched_switch(tc->kstack_sp);
    assert(second == ta);
    third = plasma_sched_switch(ta->kstack_sp);
    assert(third == tb);

    /* Put ta and tb to sleep for 5 ticks -> falls back to Priority-0 Idle task */
    plasma_sleep_ticks(5u); /* tb sleeps */
    plasma_sched_switch(tb->kstack_sp);
    /* Wait: ta was READY, put ta active and sleep ta too */
    ta = plasma_get_current_tcb();
    plasma_sleep_ticks(5u);
    idle = plasma_sched_switch(ta->kstack_sp);
    assert(idle->priority == PLASMA_IDLE_PRIORITY);

    /* Verify tickless next wakeup calculation & WFI fast-forward */
    next_cycle = plasma_tickless_next_wakeup_cycle(plasma_arch_time_get());
    assert(next_cycle == plasma_arch_time_get() + (3ULL * 1000ULL));
    plasma_idle_step(plasma_arch_time_get());
    assert(g_plasma_host_sim.wfi_count == 1u);

    /* Advance 3 ticks -> tc wakes cleanly and preempts */
    plasma_sched_tick();
    plasma_sched_tick();
    plasma_sched_tick();
    assert(plasma_sched_switch(idle->kstack_sp) == tc);
}

static void test_8_region_mpu_priority_lock_and_fault_containment(void) {
    uint8_t region = 0xFFu;
    plasma_tcb_t *ta = NULL, *tb = NULL;
    plasma_tcb_t *resumed;
    uint32_t b_lock = 0u, l_lock = 0u;

    plasma_host_sim_reset(0u, 50000000u, 96u, true);
    assert(plasma_kernel_init(1000u) == PLASMA_OK);
    assert(plasma_mpu_init_static(0x10000100u, 0x10001800u, 0x10002000u, 0x10005000u) == PLASMA_OK);

    assert(plasma_task_create(&ta, dummy_task_a, NULL, 8u,
                              0x10003000u, 512u, (uint32_t)(uintptr_t)(g_kstack_a + 512u), 0u) == PLASMA_OK);
    assert(plasma_task_create(&tb, dummy_task_b, NULL, 6u,
                              0x10003400u, 512u, (uint32_t)(uintptr_t)(g_kstack_b + 512u), 0u) == PLASMA_OK);
    assert(plasma_task_configure_data_mpu(ta, 0x10004800u, 256u) == PLASMA_OK);
    /* Non-256B-aligned region must be rejected */
    assert(plasma_task_configure_data_mpu(ta, 0x10004810u, 256u) == PLASMA_ERR_INVAL);

    assert(plasma_sched_start_selection() == ta);

    /* 1. Null Guard Region 0 denies User R/W/X */
    assert(!plasma_mpu_check_access(0x00000000u, false, MS32_MPU_R, &region, false, false));
    assert(region == PLASMA_MPU_REG_NULL_GUARD);

    /* 2. Shared Code Region 1 allows User R|X, denies User W */
    assert(plasma_mpu_check_access(0x10000200u, false, MS32_MPU_X, &region, false, false));
    assert(region == PLASMA_MPU_REG_SHARED_CODE);
    assert(!plasma_mpu_check_access(0x10000200u, false, MS32_MPU_W, &region, false, false));
    assert(region == PLASMA_MPU_REG_SHARED_CODE);

    /* 3. MMIO Region 2 denies User RW, allows Kernel RW */
    assert(!plasma_mpu_check_access(0xF0000000u, false, MS32_MPU_W, &region, false, false));
    assert(region == PLASMA_MPU_REG_KERN_MMIO);
    assert(plasma_mpu_check_access(0xF0000000u, true, MS32_MPU_W, &region, false, false));

    /* 4. Task A stack active page [0x10003100..0x100031FF] passes via Region 3 (< Region 6!) */
    assert(plasma_mpu_check_access(0x10003180u, false, MS32_MPU_W, &region, false, false));
    assert(region == PLASMA_MPU_REG_TASK_STACK);

    /* 5. Task A stack overflow guard page [0x10003000..0x100030FF] falls through to Region 6 Kernel-only! */
    assert(!plasma_mpu_check_access(0x10003080u, false, MS32_MPU_W, &region, false, false));
    assert(region == PLASMA_MPU_REG_KERN_RAM);

    /* 6. Task A private data [0x10004800..0x100048FF] passes via Region 4 */
    assert(plasma_mpu_check_access(0x10004810u, false, MS32_MPU_W, &region, false, false));
    assert(region == PLASMA_MPU_REG_TASK_DATA);

    /* 7. LOCK bit makes static Region 0 immutable until reset */
    assert(plasma_mpu_set_dynamic_region(PLASMA_MPU_REG_NULL_GUARD, 0u, 0u) == PLASMA_ERR_PERM);
    plasma_arch_mpu_write_region(PLASMA_MPU_REG_NULL_GUARD, 0u, 0u);
    plasma_arch_mpu_read_region(PLASMA_MPU_REG_NULL_GUARD, &b_lock, &l_lock);
    assert((b_lock & MS32_MPU_LOCK) != 0u);

    /* 8. Fault Quarantine isolates ta and switches cleanly to tb */
    resumed = plasma_on_mpu_fault(0x10003080u, 0x00000628u, ta->kstack_sp, PLASMA_FAULT_QUARANTINE);
    assert(resumed == tb);
    assert(ta->state == PLASMA_TASK_FAULTED);
    assert(ta->fault_count == 1u);
    assert(plasma_mpu_get_fault_info().total_faults == 1u);
    assert(plasma_mpu_get_fault_info().last_fault_region == 6u);
}

static void test_priority_inheritance_mutex_semaphore_queue_and_slab(void) {
    plasma_tcb_t *t_low = NULL, *t_high = NULL;
    plasma_mutex_t mtx;
    plasma_sem_t sem;
    plasma_msg_queue_t q;
    plasma_mem_pool_t pool;
    uint32_t pool_buf[8 * 4]; /* 8 blocks of 16 bytes */
    void *p1, *p2;
    uint32_t out_w = 0u;

    plasma_host_sim_reset(0u, 50000000u, 96u, false);
    assert(plasma_kernel_init(1000u) == PLASMA_OK);

    assert(plasma_task_create(&t_low, dummy_task_a, NULL, 4u,
                              0x10003000u, 512u, (uint32_t)(uintptr_t)(g_kstack_a + 512u), 0u) == PLASMA_OK);
    assert(plasma_task_create(&t_high, dummy_task_b, NULL, 20u,
                              0x10003400u, 512u, (uint32_t)(uintptr_t)(g_kstack_b + 512u), 0u) == PLASMA_OK);

    plasma_mutex_init(&mtx);

    /* t_low acquires mutex */
    t_low->state = PLASMA_TASK_RUNNING;
    {
        extern plasma_tcb_t *g_plasma_current_tcb;
        g_plasma_current_tcb = t_low;
        assert(plasma_mutex_lock(&mtx) == PLASMA_OK);
        assert(plasma_mutex_lock(&mtx) == PLASMA_ERR_STATE); /* Recursive guard */

        /* t_high contends -> t_low inherits priority 20! */
        g_plasma_current_tcb = t_high;
        assert(plasma_mutex_lock(&mtx) == PLASMA_ERR_BUSY);
        assert(t_low->priority == 20u);
        assert(mtx.priority_inherited);

        /* t_low unlocks -> t_low drops back to prio 4 and ownership passes to t_high! */
        g_plasma_current_tcb = t_low;
        assert(plasma_mutex_unlock(&mtx) == PLASMA_OK);
    }
    assert(t_low->priority == 4u);
    assert(mtx.owner == t_high);
    assert(t_high->state == PLASMA_TASK_READY);

    /* Semaphore & Ring Queue */
    assert(plasma_sem_init(&sem, 1u, 2u) == PLASMA_OK);
    assert(plasma_sem_trywait(&sem) == PLASMA_OK);
    assert(plasma_sem_trywait(&sem) == PLASMA_ERR_BUSY);
    assert(plasma_sem_post(&sem) == PLASMA_OK);

    assert(plasma_queue_init(&q, 4u) == PLASMA_OK);
    assert(plasma_queue_send(&q, 0xCAFE0001u) == PLASMA_OK);
    assert(plasma_queue_send(&q, 0xCAFE0002u) == PLASMA_OK);
    assert(plasma_queue_count(&q) == 2u);
    assert(plasma_queue_recv(&q, &out_w) == PLASMA_OK && out_w == 0xCAFE0001u);

    /* Deterministic Slab Pool + double-free protection */
    assert(plasma_pool_init(&pool, pool_buf, 16u, 8u) == PLASMA_OK);
    p1 = plasma_pool_alloc(&pool);
    p2 = plasma_pool_alloc(&pool);
    assert(p1 != NULL && p2 != NULL && p1 != p2);
    assert(plasma_pool_free_count(&pool) == 6u);
    assert(plasma_pool_free(&pool, p1) == PLASMA_OK);
    assert(plasma_pool_free(&pool, p1) == PLASMA_ERR_STATE); /* Double-free caught */
    assert(plasma_pool_free(&pool, (void *)((uintptr_t)p2 + 4u)) == PLASMA_ERR_INVAL); /* Misaligned ptr caught */
}

static void test_nucleus_soc_drivers_crc_wdt_pwm_uart_and_hil_ipc(void) {
    plasma_soc_caps_t caps;
    plasma_hil_frame_t rx_frame;
    uint8_t byte_out = 0u;
    uint32_t crc;

    plasma_host_sim_reset(1u, 75000000u, 96u, true);
    plasma_soc_discover(&caps);
    assert(caps.nucleus_n1_present);
    assert(caps.board_id == 1u);
    assert(caps.clk_freq_hz == 75000000u);
    assert(caps.tcm_kb == 96u);
    assert(caps.has_fpu && caps.has_wdt && caps.has_pwm && caps.has_crc_trng);

    /* UART0 dynamic baud from 75 MHz clock & RX ISR ring buffer */
    plasma_uart_init(115200u);
    assert(g_plasma_host_sim.uart_baud_div == (75000000u / 115200u));
    plasma_uart_puts("PLASMA-OK\n");
    assert(strstr(g_plasma_host_sim.uart_tx_buf, "PLASMA-OK\r\n") != NULL);
    plasma_host_sim_inject_uart_rx('Z');
    plasma_uart_rx_isr();
    assert(plasma_uart_read_buffered(&byte_out) == 0 && byte_out == 'Z');

    /* IEEE 802.3 CRC-32 ("123456789" == 0xCBF43926) */
    crc = plasma_crc32_compute("123456789", 9u);
    assert(crc == 0xCBF43926u);

    /* Windowed WDT prewarn ISR + kick */
    plasma_wdt_start(100u, 0u, true);
    assert((g_plasma_host_sim.wdt_status & WDT_STS_LOCKED) != 0u);
    plasma_host_sim_advance_time(60u * 75000u);
    assert((g_plasma_host_sim.wdt_status & WDT_STS_PREWARN_PEND) != 0u);
    plasma_wdt_prewarn_isr();
    assert(g_plasma_host_sim.wdt_kicks == 1u);
    assert((g_plasma_host_sim.wdt_status & WDT_STS_PREWARN_PEND) == 0u);

    /* PWM + GPIO + TRNG + DMA0 */
    plasma_pwm_configure(74u, 1000u, false);
    plasma_pwm_set_duty(0u, 250u, true, false);
    assert(g_plasma_host_sim.tim_ccr[0] == 250u);
    assert(plasma_trng_u32() != 0u);
    assert(plasma_dma_copy32(0x10004000u, 0x10003000u, 64u) == PLASMA_OK);

    /* Dual-Board HIL_LINK Framed IPC (loopback mode + CRC validation) */
    plasma_hil_init(true, true);
    assert(plasma_hil_send_frame(0x42u, 7u, 0xDEADBEEFu) == PLASMA_OK);
    plasma_hil_rx_isr();
    assert(plasma_hil_recv_frame(&rx_frame) == PLASMA_OK);
    assert(rx_frame.magic == PLASMA_HIL_FRAME_MAGIC);
    assert(rx_frame.src_board == 1u);
    assert(rx_frame.msg_type == 0x42u);
    assert(rx_frame.seq_num == 7u);
    assert(rx_frame.payload == 0xDEADBEEFu);

    /* Corrupt CRC word on wire -> must reject with PLASMA_ERR_CRC */
    plasma_host_sim_inject_hil_word(0x4201504Cu); /* magic=0x504C, src_board=1, msg_type=0x42 */
    plasma_host_sim_inject_hil_word(1u);          /* seq */
    plasma_host_sim_inject_hil_word(0x12345678u); /* payload */
    plasma_host_sim_inject_hil_word(0xBAD00000u); /* corrupted CRC */
    plasma_hil_rx_isr();
    assert(plasma_hil_recv_frame(&rx_frame) == PLASMA_ERR_CRC);
}

static uint32_t g_oneshot_hits = 0u;
static uint32_t g_periodic_hits = 0u;
static uint32_t g_dma_cb_calls = 0u;
static bool     g_dma_cb_ok = false;

static void on_oneshot_timer(void *arg) {
    g_oneshot_hits += (uint32_t)(uintptr_t)arg;
}

static void on_periodic_timer(void *arg) {
    (void)arg;
    g_periodic_hits++;
}

static void on_dma_done(bool ok, void *arg) {
    (void)arg;
    g_dma_cb_calls++;
    g_dma_cb_ok = ok;
}

static void test_software_timers_and_tickless_deadlines(void) {
    plasma_sw_timer_t *t_one = NULL;
    plasma_sw_timer_t *t_per = NULL;
    uint32_t i;

    plasma_host_sim_reset(0u, 50000000u, 128u, false);
    assert(plasma_kernel_init(1000u) == PLASMA_OK);
    plasma_timer_subsystem_init();
    g_oneshot_hits = 0u;
    g_periodic_hits = 0u;

    assert(plasma_timer_create(&t_one, "oneshot", 3u, PLASMA_TIMER_ONESHOT, on_oneshot_timer, (void *)7u) == PLASMA_OK);
    assert(plasma_timer_create(&t_per, "periodic", 2u, PLASMA_TIMER_PERIODIC, on_periodic_timer, NULL) == PLASMA_OK);
    assert(plasma_timer_active_count() == 0u);
    assert(plasma_timer_earliest_deadline(0u) == 0xFFFFFFFFFFFFFFFFULL);

    assert(plasma_timer_start(t_one) == PLASMA_OK);
    assert(plasma_timer_start(t_per) == PLASMA_OK);
    assert(plasma_timer_active_count() == 2u);
    assert(plasma_timer_earliest_deadline(0u) == 2u);

    for (i = 0u; i < 4u; i++) {
        (void)plasma_sched_tick();
    }
    /* At ticks 1..4: periodic fired at 2 & 4; one-shot fired once at 3 */
    assert(g_periodic_hits == 2u);
    assert(g_oneshot_hits == 7u);
    assert(!t_one->active);
    assert(t_per->active);
    assert(plasma_timer_active_count() == 1u);
    assert(plasma_timer_earliest_deadline(4u) == 6u);

    assert(plasma_timer_change_period(t_per, 5u) == PLASMA_OK);
    assert(plasma_timer_earliest_deadline(4u) == 9u);
    assert(plasma_timer_stop(t_per) == PLASMA_OK);
    assert(plasma_timer_delete(t_one) == PLASMA_OK);
    assert(plasma_timer_delete(t_per) == PLASMA_OK);
    assert(plasma_timer_active_count() == 0u);
}

static void test_event_groups_or_and_autoclear_and_multiwaiter(void) {
    plasma_event_group_t eg;
    plasma_tcb_t *ta = NULL;
    plasma_tcb_t *tb = NULL;
    uint32_t out = 0u;

    plasma_host_sim_reset(0u, 50000000u, 128u, false);
    assert(plasma_kernel_init(1000u) == PLASMA_OK);
    assert(plasma_task_create(&ta, dummy_task_a, NULL, 12u, 0x10004000u, 512u,
                              (uint32_t)(uintptr_t)(g_kstack_a + 512u), 0u) == PLASMA_OK);
    assert(plasma_task_create(&tb, dummy_task_b, NULL, 10u, 0x10004200u, 512u,
                              (uint32_t)(uintptr_t)(g_kstack_b + 512u), 0u) == PLASMA_OK);
    (void)plasma_sched_start_selection(); /* ta is current */

    plasma_event_init(&eg);
    /* Wait-ALL for bits 0x05 when not yet set blocks ta */
    assert(plasma_event_wait(&eg, 0x05u, PLASMA_EVENT_WAIT_ALL | PLASMA_EVENT_AUTO_CLEAR, &out) == PLASMA_ERR_BUSY);
    assert(ta->state == PLASMA_TASK_BLOCKED);

    /* Setting only bit 0x01 keeps ta blocked */
    assert(plasma_event_set(&eg, 0x01u) == PLASMA_OK);
    assert(ta->state == PLASMA_TASK_BLOCKED);

    /* Setting bit 0x04 satisfies WAIT_ALL -> wakes ta cleanly and clears 0x05 due to AUTO_CLEAR */
    assert(plasma_event_set(&eg, 0x04u) == PLASMA_OK);
    assert(ta->state == PLASMA_TASK_READY);
    assert(plasma_event_get(&eg) == 0u);

    /* Switch current to tb and test immediate WAIT_ANY without blocking */
    assert(plasma_event_set(&eg, 0x0Au) == PLASMA_OK);
    assert(plasma_event_wait(&eg, 0x02u, PLASMA_EVENT_WAIT_ANY, &out) == PLASMA_OK);
    assert(out == 0x02u);
    assert(plasma_event_get(&eg) == 0x0Au);
    assert(plasma_event_clear(&eg, 0x08u) == PLASMA_OK);
    assert(plasma_event_get(&eg) == 0x02u);
}

static void test_health_supervisor_and_blackbox_recovery(void) {
    plasma_blackbox_record_t bb;

    plasma_host_sim_reset(1u, 50000000u, 128u, false);
    plasma_health_init(50u, 5u, false);
    assert(plasma_health_register_task(1u, 1u) == PLASMA_OK);
    assert(plasma_health_checkin(1u) == PLASMA_OK);
    assert(plasma_health_supervisor_poll());

    /* One missed window still tolerated (max_missed = 1) */
    assert(plasma_health_supervisor_poll());
    /* Second consecutive missed window detects task stall */
    assert(!plasma_health_supervisor_poll());

    /* Record panic telemetry -> simulate WDT reset preserving SYSCTRL.RESET_SCRATCH */
    plasma_health_record_panic(3u, MS32_EXC_MPU_FAULT, 0x10001234u, 0x10008000u, 0x7Fu);
    plasma_host_sim_trigger_wdt_reset_preserve_scratch();

    /* Re-boot kernel health monitor & confirm crash forensic recovery */
    plasma_health_init(50u, 0u, false);
    plasma_health_read_blackbox(&bb);
    assert(bb.magic == PLASMA_BLACKBOX_MAGIC);
    assert(bb.reset_cause == PLASMA_RST_WATCHDOG);
    assert(bb.fault_task_id == 3u);
    assert(bb.fault_ecause == MS32_EXC_MPU_FAULT);
    plasma_health_clear_reset_cause();
}

static void test_stack_canary_diagnostics_and_perf_counters(void) {
    uint32_t stack_buf[64];
    plasma_tcb_t *t = NULL;
    plasma_task_diag_t diag;
    uint64_t c0, c1, i0, i1;
    uint32_t hwm;

    plasma_host_sim_reset(0u, 50000000u, 128u, false);
    assert(plasma_kernel_init(1000u) == PLASMA_OK);
    plasma_diag_paint_stack(stack_buf, sizeof(stack_buf));
    assert(plasma_diag_measure_stack_used(stack_buf, sizeof(stack_buf)) == 0u);

    /* Consume top 48 bytes from ceiling downward */
    stack_buf[63] = 0x11111111u;
    stack_buf[52] = 0x22222222u;
    hwm = plasma_diag_measure_stack_used(stack_buf, sizeof(stack_buf));
    assert(hwm == 48u);

    assert(plasma_task_create(&t, dummy_task_a, NULL, 15u, 0x10004000u, 512u,
                              (uint32_t)(uintptr_t)(g_kstack_a + 512u), 0u) == PLASMA_OK);
    assert(plasma_diag_get_task_info(t->task_id, stack_buf, sizeof(stack_buf), &diag) == PLASMA_OK);
    assert(diag.priority == 15u);
    assert(diag.stack_bytes_used_hwm == 48u);
    assert(diag.stack_free_bytes == sizeof(stack_buf) - 48u);

    c0 = plasma_diag_read_cycles();
    i0 = plasma_diag_read_instret();
    plasma_host_sim_advance_time(200u);
    c1 = plasma_diag_read_cycles();
    i1 = plasma_diag_read_instret();
    assert((c1 > c0) && (i1 > i0));
    assert(plasma_diag_compute_ipc_x100(i1 - i0, c1 - c0) >= 50u);
}

static void test_spi_nor_flash_kv_store_i2c_dma_and_sdram(void) {
    uint8_t addrs[8];
    uint8_t rd_val = 0u;
    uint8_t kv_buf[32];
    uint32_t kv_len = 0u;
    const char *cfg_v1 = "CALIB-V1";
    const char *cfg_v2 = "CALIB-V2-IND";
    uint8_t flash_rx[16];

    plasma_host_sim_reset(0u, 50000000u, 128u, false);

    /* 1. SPI0 Winbond W25Q64 JEDEC ID + Bitstream Region Write-Protection */
    assert(plasma_spi_flash_read_jedec_id() == 0x00EF4017u);
    assert(plasma_spi_flash_erase_sector(0x00100000u) == PLASMA_ERR_PERM);
    assert(plasma_spi_flash_program_page(0x00200000u, cfg_v1, 8u) == PLASMA_ERR_PERM);
    assert(plasma_spi_flash_erase_sector(0x00402000u) == PLASMA_OK);
    assert(plasma_spi_flash_program_page(0x00402000u, cfg_v2, 12u) == PLASMA_OK);
    memset(flash_rx, 0, sizeof(flash_rx));
    assert(plasma_spi_flash_read(0x00402000u, flash_rx, 12u) == PLASMA_OK);
    assert(memcmp(flash_rx, cfg_v2, 12u) == 0);

    /* 2. Fail-Safe Dual-Bank CRC-32 KV Store */
    assert(plasma_kv_init(0x00100000u, 0x00401000u) == PLASMA_ERR_PERM);
    assert(plasma_kv_init(0x00400000u, 0x00401000u) == PLASMA_OK);
    assert(plasma_kv_put(0x1001u, cfg_v1, 8u) == PLASMA_OK);
    assert(plasma_kv_put(0x1001u, cfg_v2, 12u) == PLASMA_OK);
    memset(kv_buf, 0, sizeof(kv_buf));
    assert(plasma_kv_get(0x1001u, kv_buf, sizeof(kv_buf), &kv_len) == PLASMA_OK);
    assert((kv_len == 12u) && (memcmp(kv_buf, cfg_v2, 12u) == 0));

    /* 3. I2C0 Master Probe, Bus Scan, & Register R/W against Slave @ 0x50 */
    plasma_i2c_init(125u);
    assert(plasma_i2c_probe(0x50u));
    assert(!plasma_i2c_probe(0x42u));
    assert(plasma_i2c_scan_bus(addrs, 8u) == 1u);
    assert(addrs[0] == 0x50u);
    assert(plasma_i2c_write_reg(0x50u, 0x10u, 0xA7u) == PLASMA_OK);
    assert(plasma_i2c_read_reg(0x50u, 0x10u, &rd_val) == PLASMA_OK);
    assert(rd_val == 0xA7u);

    /* 4. Async DMA0 IRQ6 & SDRAM Region 7 User Window Grant */
    g_dma_cb_calls = 0u;
    g_dma_cb_ok = false;
    assert(plasma_dma_start_async(0x10009000u,
                                  0x10008000u,
                                  32u,
                                  on_dma_done,
                                  NULL) == PLASMA_OK);
    assert(g_plasma_host_sim.dma_src == 0x10008000u);
    assert(g_plasma_host_sim.dma_dst == 0x10009000u);
    assert(g_plasma_host_sim.dma_len == 32u);
    assert((plasma_arch_csr_read(MS32_CSR_IRQ_PEND) & (1u << MS32_IRQ_DMA0)) != 0u);
    assert(!plasma_dma_is_busy());
    plasma_dma_isr();
    assert((g_dma_cb_calls == 1u) && g_dma_cb_ok);
    assert((plasma_arch_csr_read(MS32_CSR_IRQ_PEND) & (1u << MS32_IRQ_DMA0)) == 0u);
    assert(plasma_sdram_grant_user_window(0u, 4096u) == PLASMA_OK);
    assert((plasma_arch_csr_read(MS32_CSR_MPU_BASE7) & 0xFFFF0000u) == 0x20000000u);
}

static void test_interactive_diagnostic_shell(void) {
    plasma_host_sim_reset(0u, 50000000u, 128u, true);
    assert(plasma_kernel_init(1000u) == PLASMA_OK);
    plasma_timer_subsystem_init();
    plasma_health_init(0u, 0u, false);
    plasma_shell_init();

    assert(plasma_shell_exec_line("help") == PLASMA_OK);
    assert(plasma_shell_exec_line("ver") == PLASMA_OK);
    assert(plasma_shell_exec_line("ps") == PLASMA_OK);
    assert(plasma_shell_exec_line("mpu") == PLASMA_OK);
    assert(plasma_shell_exec_line("timers") == PLASMA_OK);
    assert(plasma_shell_exec_line("health") == PLASMA_OK);
    assert(plasma_shell_exec_line("crc") == PLASMA_OK);
    assert(plasma_shell_exec_line("trng") == PLASMA_OK);
    assert(plasma_shell_exec_line("flash") == PLASMA_OK);
    assert(plasma_shell_exec_line("unknown_cmd") == PLASMA_ERR_INVAL);

    plasma_host_sim_inject_uart_str("ver\n");
    plasma_uart_rx_isr();
    assert(plasma_shell_poll_rx());
    assert(strstr(g_plasma_host_sim.uart_tx_buf, "Plasma RTOS " PLASMA_VERSION_STR) != NULL);
    assert(strstr(g_plasma_host_sim.uart_tx_buf, "IEEE CRC32(\"123456789\")=0xCBF43926") != NULL);
    assert(strstr(g_plasma_host_sim.uart_tx_buf, "JEDEC_ID=0x00EF4017") != NULL);
}

int main(void) {
    test_o1_clz_scheduler_round_robin_and_tickless_wfi();
    test_8_region_mpu_priority_lock_and_fault_containment();
    test_priority_inheritance_mutex_semaphore_queue_and_slab();
    test_nucleus_soc_drivers_crc_wdt_pwm_uart_and_hil_ipc();
    test_software_timers_and_tickless_deadlines();
    test_event_groups_or_and_autoclear_and_multiwaiter();
    test_health_supervisor_and_blackbox_recovery();
    test_stack_canary_diagnostics_and_perf_counters();
    test_spi_nor_flash_kv_store_i2c_dma_and_sdram();
    test_interactive_diagnostic_shell();
    printf("[C99-SUITE] All 10 Plasma RTOS C99 kernel, MPU, sync, pool, timer, event, health, flash/KV, bus & shell tests PASSED!\n");
    return 0;
}
