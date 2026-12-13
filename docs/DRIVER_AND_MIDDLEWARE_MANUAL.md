# Plasma RTOS — Integrated SoC Driver, Storage, Bus, Safety & Middleware Manual

**Version:** `0.2.0-industrial` | **Target Bus:** Nucleus Internal MMIO (`0xF000_0000 .. 0xFFFF_FFFF`, Region 2 Locked) | **Toolchain Standard:** C99 (`-std=c99 -Wall -Wextra -Werror`) + Native MS32 Assembly

---

## 1. Integrated SoC Driver Portfolio Overview

Because **Nucleus** integrates all core peripherals onto one chip and exposes feature flags via `SYSCTRL.SOC_CAPABILITY` (`0xF000_F010`, magic `0x4E31` `"N1"`), Plasma RTOS bundles deterministic drivers with compile-time and runtime capability guards:

| Peripheral / Middleware | Base Address / Config | CLIC IRQ / Priority | Key Files | Industrial Guarantees |
| :--- | :--- | :---: | :--- | :--- |
| **UART0 Console** | `0xF000_0000` | `IRQ2` / `5` | [`drivers/plasma_uart_drv.c`](file:///home/utkarsh/plasma/drivers/plasma_uart_drv.c) | Dynamic `CLK_FREQ_HZ / baud` divisor; 64B IRQ RX ring; CR/LF translation |
| **8 MB SPI NOR Flash** | `SPI0` `0xF000_2000` | `IRQ4` / `6` | [`drivers/plasma_flash_kv.c`](file:///home/utkarsh/plasma/drivers/plasma_flash_kv.c) | Hard blocks erase/write below `0x400000` (`PLASMA_ERR_PERM`) to protect FPGA bitstream & Boot ROM |
| **Dual-Bank KV Store** | Flash `>= 0x400000` | — | [`include/plasma_flash_kv.h`](file:///home/utkarsh/plasma/include/plasma_flash_kv.h) | Power-fail-safe A/B ping-pong sectors with sequence counters & IEEE CRC-32 (`KV32`) |
| **I2C0 Master & Scanner** | `0xF000_3000` | `IRQ5` / `6` | [`drivers/plasma_bus_drv.c`](file:///home/utkarsh/plasma/drivers/plasma_bus_drv.c) | Open-drain START/STOP/ACK/NACK state machine + `0x08..0x77` bus probe |
| **Async DMA0 Engine** | `0xF000_4000` | `IRQ6` / `7` | [`drivers/plasma_bus_drv.c`](file:///home/utkarsh/plasma/drivers/plasma_bus_drv.c), [`kernel/asm/plasma_drivers.s`](file:///home/utkarsh/plasma/kernel/asm/plasma_drivers.s) | Word-aligned burst offload with ISR completion callback; coherent with `LR.W`/`SC.W` snoop |
| **Windowed WDT Safety** | `0xF000_5000` | `IRQ8` / `15` | [`kernel/src/plasma_health.c`](file:///home/utkarsh/plasma/kernel/src/plasma_health.c), [`drivers/plasma_timer_wdt_drv.c`](file:///home/utkarsh/plasma/drivers/plasma_timer_wdt_drv.c) | `"WDT1"` kick, early pre-warning ISR (`prio 15`), black-box tag in `SYSCTRL.RESET_SCRATCH` |
| **PWM0 Heartbeat & Capture** | `0xF000_6000` | `IRQ9` / `6` | [`drivers/plasma_timer_wdt_drv.c`](file:///home/utkarsh/plasma/drivers/plasma_timer_wdt_drv.c) | Channel 0 hardware heartbeat + prescaled period/duty control |
| **IEEE CRC-32 & TRNG** | `0xF000_7000` | — | [`drivers/plasma_periph_drv.c`](file:///home/utkarsh/plasma/drivers/plasma_periph_drv.c), [`kernel/asm/plasma_drivers.s`](file:///home/utkarsh/plasma/kernel/asm/plasma_drivers.s) | Auto-detects `SOC_CAPABILITY[10]` for single-cycle HW CRC (`0xCBF43926`) with transparent SW fallback |
| **Dual-Board `HIL_LINK`** | `0xF000_8000` | `IRQ7` / `8` | [`drivers/plasma_hil_drv.c`](file:///home/utkarsh/plasma/drivers/plasma_hil_drv.c), [`kernel/src/plasma_hil_ipc.c`](file:///home/utkarsh/plasma/kernel/src/plasma_hil_ipc.c) | Crossed PMOD CDC link with 4-word framed protocol (`0x504C`, seq, payload, CRC-32) |
| **GPIO External IRQs** | `0xF000_1000` | `IRQ3` / `6` | [`drivers/plasma_periph_drv.c`](file:///home/utkarsh/plasma/drivers/plasma_periph_drv.c) | Direction, masked output, rising-edge pending W1C clear |
| **Software Timer Daemon** | `PLASMA_MAX_TIMERS=16` | SysTick-driven | [`kernel/src/plasma_timer.c`](file:///home/utkarsh/plasma/kernel/src/plasma_timer.c) | One-shot & periodic timers integrated with tickless `WFI` earliest-deadline computation |
| **32-bit Event Flag Groups** | Up to `16` waiters | — | [`kernel/src/plasma_event.c`](file:///home/utkarsh/plasma/kernel/src/plasma_event.c) | `WAIT_ANY` (`OR`), `WAIT_ALL` (`AND`), atomic `AUTO_CLEAR` on wakeup |
| **Diagnostic Shell (`psh`)** | `UART0` (`96 B` line) | — | [`services/shell/plasma_shell.c`](file:///home/utkarsh/plasma/services/shell/plasma_shell.c) | Built-in live inspection: `ver`, `ps`, `mpu`, `timers`, `health`, `crc`, `trng`, `hil`, `flash`, `reboot` |

---

## 2. Bitstream-Safe 8 MB SPI NOR Flash & Fail-Safe Key-Value Store

On the Sipeed Tang Primer 25K Dock (`GW5A-LV25MG121`), the on-board `8 MB` Winbond `W25Q64` SPI NOR Flash (`JEDEC_ID = 0x00EF4017`) is shared between the Gowin FPGA bitstream (`0x000000`), Nucleus Boot ROM slots (`0x200000..0x3FFFFF`), and non-volatile application storage (`0x400000..0x7FFFFF`).

### Hardware-Enforced Write-Protection Boundary (`flash_bounds_safe_write`)
In [`drivers/plasma_flash_kv.c`](file:///home/utkarsh/plasma/drivers/plasma_flash_kv.c), `plasma_spi_flash_erase_sector()` and `plasma_spi_flash_program_page()` reject any transaction touching `[0x000000 .. 0x3FFFFF]` with **`PLASMA_ERR_PERM`**, guaranteeing that RTOS firmware or user tasks can **never brick the FPGA bitstream or primary/recovery boot images**.

### Power-Fail-Safe A/B KV Store (`PLASMA_KV_MAGIC = 0x4B563332` `"KV32"`)
- Two independent `4 KB` NOR sectors (`bank_a_offset`, `bank_b_offset`, both `>= 0x400000`) hold `plasma_kv_record_t` frames (`48` bytes: `magic`, monotonic `seq`, `key`, `len`, `value[32]`, IEEE `crc32`).
- Every `plasma_kv_put()` increments `seq`, computes hardware/software IEEE 802.3 CRC-32, erases & programs the alternating standby bank, and commits atomically.
- On cold power-up, `plasma_kv_get()` validates `magic` and `crc32` across both banks and returns the record with the highest valid `seq` — surviving brownouts mid-erase or mid-program cleanly.

---

## 3. Windowed Watchdog Health Supervisor & Black-Box Crash Recovery

[`include/plasma_health.h`](file:///home/utkarsh/plasma/include/plasma_health.h) and [`kernel/src/plasma_health.c`](file:///home/utkarsh/plasma/kernel/src/plasma_health.c) implement industrial fault supervision:

1. **Task Heartbeat Quorum (`PLASMA_MAX_TASKS = 16`):**
   Monitored safety tasks call `plasma_health_checkin(task_id)`. `plasma_health_supervisor_poll()` verifies every registered task checked in within its allowed missed-window budget before kicking Nucleus WDT (`WDT_KEY = 0x57445431` `"WDT1"`). If any critical task deadlocks cleanly, the supervisor withholds the WDT kick, allowing hardware `WDT` pre-warning (`IRQ8`, priority `15`) and reset recovery.
2. **Survivable Black-Box Crash Tag (`SYSCTRL.RESET_SCRATCH @ 0xF000_F018`):**
   Nucleus preserves `RESET_SCRATCH` across both soft resets and Watchdog resets (`RESET_CAUSE == 2`). Before reset or quarantine, `plasma_mpu.s` and `plasma_health_record_panic()` write `0xB000_0000 | (task_id << 8) | ecause`. On reboot, `plasma_health_init()` reads `RESET_CAUSE` and reconstructs `plasma_blackbox_record_t` (`PLASMA_BLACKBOX_MAGIC = "PBB1"`).

---

## 4. Stack Canary Telemetry (`0xA55AA55A`), Software Timers & Event Flags

- **Hardware & C99 Stack High-Water Marking (`plasma_diag.h`):**
  Every User task stack (`256 B` active page above a `256 B` locked guard page) is painted with `0xA55AA55A` at task creation (`plasma_task_create` / `plasma_diag_paint_stack`). Syscall `12` (`SYS_STACK_USED`) and `plasma_diag_measure_stack_used()` scan untouched canary words from the stack floor upward to report exact byte watermark consumption live.
- **Cycle-Accurate IPC Profiling:**
  `SYS_GET_CYCLES` (`syscall 14`) and `plasma_diag_read_cycles()` / `plasma_diag_read_instret()` execute synchronized `hi/lo/hi` 64-bit reads over `CYCLE`/`CYCLEH` and `INSTRET`/`INSTRETH` CSRs to compute instructions-per-cycle (`IPC × 100`) without rollover glitches.
- **Tickless-Aware Software Timer Daemon (`plasma_timer.h`):**
  Up to `16` one-shot or periodic timers advance in `plasma_sched_tick()`. `plasma_timer_earliest_deadline(now)` feeds the tickless `WFI` allocator (`plasma_sched.c`) so the CPU sleeps cleanly until `min(next_sleeping_task, next_sw_timer)`.
- **32-Bit Event Groups (`plasma_event.h`):**
  Supports non-blocking polling or blocking task transitions with `PLASMA_EVENT_WAIT_ANY`, `PLASMA_EVENT_WAIT_ALL`, and race-free `PLASMA_EVENT_AUTO_CLEAR`.

---

## 5. Async DMA0, I2C0 Bus Discovery & External SDRAM Granting

- **Async `DMA0` (`plasma_bus_drv.c` + `plasma_drivers.s`):**
  Programs `SRC`, `DST`, `LEN`, and `CTRL = START | IRQ_EN | INC_SRC | INC_DST`. Nucleus coerently snoops DMA bursts against active `LR.W`/`SC.W` reservations, raising `IRQ6` (`prio 7`) on completion where `plasma_dma_isr()` clears `DONE|ERR` W1C status and invokes the user callback.
- **`I2C0` Master (`0xF000_3000`):**
  Implements full START, 7-bit address R/W, repeated START for register reads, NACK detection (`PLASMA_ERR_IO`), STOP, and 7-bit bus scan (`0x08..0x77`).
- **Dynamic User `SDRAM` Grant (`Region 7`):**
  `plasma_sdram_grant_user_window(offset, size)` checks `SOC_CAPABILITY.has_sdram` and configures dynamic MPU `Region 7` (`EN | R | W | USER | CACHE`) inside `[0x2000_0000 .. 0x23FF_FFFF]` without relaxing static Regions `0, 1, 2, 6`.

---

## 6. Interactive Diagnostic Shell (`psh`) Commands

Call `plasma_shell_init()` during boot and invoke `plasma_shell_poll_rx()` inside a low-priority maintenance task or `UART0` consumer loop:

| Command | Action |
| :--- | :--- |
| `help` | List available diagnostic commands |
| `ver` | Query `SYSCTRL` (`BOARD_ID`, `CLK_FREQ_HZ`, `TCM_KB`, RTOS version `0.2.0-industrial`) |
| `ps` | Dump scheduler ticks, context switch count, `ready_bitmap`, and all active `16` TCB slots |
| `mpu` | Report isolated MPU fault count, faulting address `ETVAL`, and faulting region |
| `timers` | Print number of active software timers (`0..16`) |
| `health` | Print `SYSCTRL.RESET_CAUSE` and survived `RESET_SCRATCH` black-box panic tag |
| `crc` | Run live `"123456789"` IEEE 802.3 CRC-32 self-test (`0xCBF43926`) |
| `trng` | Sample 32-bit entropy word from `CRC_TRNG` (`0xF000_7014`) |
| `hil` | Inspect `HIL_LINK` PMOD status word (`0xF000_8008`) |
| `flash` | Probe `SPI0` Winbond NOR Flash `JEDEC_ID` (`0x00EF4017`) |
| `reboot` | Write `0x52535431` (`"RST1"`) to `SYSCTRL.SOFT_RESET` |
