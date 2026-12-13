# Plasma RTOS — Deterministic Hard Real-Time Operating System for Manuscript-32 & Nucleus SoC

[![Version](https://img.shields.io/badge/version-0.2.0--industrial-blue.svg)](file:///home/utkarsh/plasma/PROGRESS.md)
[![License](https://img.shields.io/badge/License-Apache_2.0-green.svg)](file:///home/utkarsh/plasma/LICENSE)
[![ISA](https://img.shields.io/badge/ISA-Manuscript--32_v1.0.0-purple.svg)](file:///home/utkarsh/manuscript)
[![SoC](https://img.shields.io/badge/SoC-Nucleus_Single--Chip-orange.svg)](file:///home/utkarsh/nucleus)

**Plasma RTOS** (`/home/utkarsh/plasma`) is an industrial-grade, open-source hard real-time operating system built natively from the ground up for the **Manuscript-32 (`MS32`)** instruction set architecture ([`/home/utkarsh/manuscript`](file:///home/utkarsh/manuscript)) and the **Nucleus** single-chip CPU System-on-Chip ([`/home/utkarsh/nucleus`](file:///home/utkarsh/nucleus)).

Rather than porting a generic kernel onto off-the-shelf silicon, **Manuscript-32**, **Nucleus**, and **Plasma** are vertically co-designed as one cohesive stack — pairing deterministic 5-stage `2R1W` hardware primitives (`clz`, `AUTO_SP_SWAP`, `256 B` Base+Limit `LOCK` MPU, 32-line `CLIC`, `Zfx ACC64`, Lazy `PSW.FPU_EN`, `LR/SC` DMA-coherent atomics, `HIL_LINK` CDC FIFOs, and Stage-0 CRC-32 Boot ROM) directly with a memory-protected, fault-resilient RTOS kernel, bitstream-safe non-volatile storage, watchdog crash forensics, and live hardware telemetry.

Plasma targets **any FPGA board** running the Nucleus Wishbone B4 or AMBA AXI4-Lite wrappers while shipping first-class Board Support and Dual-Board Hardware-in-the-Loop (HIL) clustering for **2 × Sipeed Tang Primer 25K Dock (`GW5A-LV25MG121`)**.

---

## 1. Tri-Repository Vertical Ecosystem & Licensing Strategy

| Layer | Repository | Open-Source License | Rationale |
| :---: | :--- | :--- | :--- |
| **1. ISA & Toolchain** | [`/home/utkarsh/manuscript`](file:///home/utkarsh/manuscript) | **Apache License 2.0** (`Apache-2.0`) | Permissive software/spec adoption with explicit patent grant + trademark protection (`NOTICE`) for assemblers, linkers, and ISA specs. |
| **2. CPU SoC Silicon** | [`/home/utkarsh/nucleus`](file:///home/utkarsh/nucleus) | **Apache-2.0 WITH SHL-2.1** | Solderpad Hardware License v2.1 adapts Apache-2.0 precisely for SystemVerilog RTL, netlists, bitstreams, and physical silicon synthesis. |
| **3. Plasma RTOS** | [`/home/utkarsh/plasma`](file:///home/utkarsh/plasma) | **Apache License 2.0** (`Apache-2.0`) | Standard commercial-friendly permissive license matching FreeRTOS/Zephyr enterprise expectations with clear patent protection. |

```text
+=========================================================================================+
| LAYER 1: /home/utkarsh/manuscript  (ISA Spec & Toolchain — Apache-2.0)                  |
|   spec/ms32_isa.json -> 146 Insns, 58 CSRs, 12 Exceptions, Zero Opcode Collisions       |
|   Generates: ms32_csr.h, ms32_abi.h, ms32_intrinsics.h, ms32_equ.inc, linker scripts     |
+=========================================================================================+
                                          │ (scripts/sync_contracts.py)
                                          ▼
+=========================================================================================+
| LAYER 2: /home/utkarsh/nucleus     (Single-Chip CPU SoC — Apache-2.0 WITH SHL-2.1)       |
|   5-Stage Pipeline + 2R1W S-SRAM + AUTO_SP_SWAP + 8x256B MPU w/ LOCK + 32-Line CLIC     |
|   64b TIMECMP + WFI + 4x 18x18 DSP ACC64 + Optional FPU + 16KB Boot ROM + 64/96KB TCM   |
|   11 Peripherals (UART0/GPIO/SPI0/I2C0/DMA0/WDT/PWM0/CRC_TRNG/HIL_LINK/SDRAM/SYSCTRL)   |
+=========================================================================================+
                                          │ (Single-Binary Dynamic SYSCTRL Discovery)
                                          ▼
+=========================================================================================+
| LAYER 3: /home/utkarsh/plasma      (Industrial Hard RTOS v0.2.0 — Apache-2.0)           |
|   - O(1) CLZ 32-Prio Scheduler (16 TCBs)  - 8-Region Hardware MPU + 256B Stack Guards   |
|   - Self-Healing TASK_FLAG_RESTART        - Lazy PSW.FPU_EN Pool + Zfx ACC64 Frames     |
|   - Priority-Inheritance LR/SC Mutexes    - Event Groups (ANY/ALL/AUTO_CLEAR)           |
|   - Tickless WFI + 16x Software Timers    - WDT Health Quorum + RESET_SCRATCH Black-Box |
|   - Bitstream-Safe 8MB SPI Flash KV Store - I2C0 Master + Async DMA0 IRQ6 + SDRAM Win   |
|   - Framed CRC-32 Dual-Board HIL_LINK IPC - Interactive `psh` Shell + Canary HWM Stats  |
+=========================================================================================+
```

---

## 2. Core RTOS Architecture & Industrial Feature Set (`v0.2.0-industrial`)

### Kernel, Scheduling & Context Isolation
- **Constant-Time `O(1)` 32-Priority Scheduler:** Uses Manuscript-32 hardware `clz` (`31 - clz(g_ready_bitmap)`) across **16 TCBs** (`64 B` fixed `plasma_tcb_t`), supporting round-robin time-slicing among equal-priority peers and tickless `WFI` sleep driven by `min(next_task_wakeup, next_sw_timer)`.
- **Zero-Fault `AUTO_SP_SWAP` Traps (`trap_entry.s`):** On every trap or interrupt from unprivileged User mode (`PRIV=0`), silicon atomically saves `r2/sp -> CSR_USP` and switches `sp <- CSR_KSP`. A corrupted User stack pointer can **never crash Kernel trap prologues**.
- **Canonical 144-Byte `MS32-EABI` Context Frame:** Saves `EPC`, `EPSW`, `RA`, `USP`, all GPRs (`TP = current tcb*`), plus `Zfx` 64-bit DSP accumulator (`ACC_LO`/`ACC_HI`), aligned cleanly to `16` bytes (`9 × 16`).
- **Lazy IEEE-754 FPU Context Switching:** Pure integer tasks boot with `EPSW.FPU_EN = 0` and pay **zero save/restore cycles**. First floating-point instruction traps via `EXC_ILLEGAL_INSTR (2)` to lazily swap the `136 B` (`f0..f31` + `FCSR`) state in a `16`-slot pool.
- **8-Region Hardware MPU & 256 B Stack Guard Pages:**
  - Static **`LOCK`** regions: `Region 0` Null Guard (`0x0000_0000..0x0000_00FF`), `Region 1` Executable Code/Rodata (`USER R|X`), `Region 2` Kernel-only MMIO (`0xF000_0000..0xFFFF_FF00`), `Region 6` Kernel RAM & Stack Overflow Guard Pages (`__data_start..__bss_end`).
  - Dynamic per-task regions (`< Region 6` priority): `Region 3` active `256 B` User stack (leaving lower `256 B` guard page caught by `Region 6`), `Region 4` private scratchpad, `Region 5` opt-in `TASK_FLAG_ALLOW_IPC` shared window, and `Region 7` SDRAM/external IP grant.
- **Fault Containment & Self-Healing (`TASK_FLAG_RESTART`):**
  Hardware MPU violations isolate faulted tasks without crashing siblings, log `0xB000_0000 | (task_id << 8) | ecause` to `SYSCTRL.RESET_SCRATCH`, and either quarantine (`STATE_FAULTED`) or cleanly rebuild the `144 B` entry frame (`a0 = fault_count`) on first fault.

### Synchronization, IPC, Timers & Diagnostics
- **Priority-Inheritance Mutexes & Lock-Free Primitives:** `LR.W.AQ`/`SC.W.RL` fast-path mutexes with automatic temporary holder priority elevation (`owner_orig_prio`), counting semaphores, multi-producer/multi-consumer ring queues, and `O(1)` 64-block fixed-size slab allocator with double-free detection (`plasma_mem.c`).
- **32-Bit Event Flag Groups (`plasma_event.h`):** Supports `PLASMA_EVENT_WAIT_ANY` (`OR`), `PLASMA_EVENT_WAIT_ALL` (`AND`), and atomic `AUTO_CLEAR`.
- **Software Timer Daemon (`plasma_timer.h`):** `16` one-shot or periodic deadline timers integrated directly with tickless `WFI` earliest-deadline selection.
- **Safety Watchdog Health Supervisor & Crash Black-Box (`plasma_health.h`):** Tracks heartbeats from up to `16` safety tasks before kicking Windowed Watchdog (`WDT_KEY = "WDT1"`); reconstructs `plasma_blackbox_record_t` (`"PBB1"`) across soft/WDT resets via `SYSCTRL.RESET_SCRATCH`.
- **Canary Stack HWM & Cycle/IPC Telemetry (`plasma_diag.h`):** Paints stacks with `0xA55AA55A`, measures live byte watermarks (`SYS_STACK_USED`), and samples 64-bit `CYCLE`/`INSTRET` counters glitch-free.
- **Interactive Diagnostic Shell (`psh`, `plasma_shell.h`):** Built-in serial commands: `help`, `ver`, `ps`, `mpu`, `timers`, `health`, `crc`, `trng`, `hil`, `flash`, `reboot`.

### Native `SYSCALL` ABI (`0 .. 14`)
| Syscall | Name | Inputs -> Outputs | Role |
| :---: | :--- | :--- | :--- |
| `0` | `SYS_EXIT` | `a0 = code` -> halted | Writes `SIM_EXIT` & halts |
| `1..2` | `SYS_YIELD` / `SYS_SLEEP` | `a0 = ticks` | Voluntary yield / tickless sleep |
| `3..4` | `SYS_UART_PUTS` / `SYS_GET_TICKS` | `a0 = str` / -> `a0:a1` | Console print / 64b tick read |
| `5..6` | `SYS_HIL_SEND` / `SYS_HIL_RECV` | `a0 = word` / -> `(a0, a1)` | `HIL_LINK` cluster TX/RX |
| `7..8` | `SYS_TASK_DONE` / `SYS_MPU_FAULTS` | -> `a0 = fault_cnt` | Task return cleanup / fault stats |
| `9..10` | `SYS_CRC32` / `SYS_BOARD_ID` | `(a0, a1)` -> `a0` / -> `id` | Hardware/SW CRC-32 / Board ID |
| `11..14` | `SYS_GET_STATS` / `SYS_STACK_USED` / `SYS_BLACKBOX_INFO` / `SYS_GET_CYCLES` | -> telemetry words | Stats, `0xA55AA55A` HWM, Black-Box `RESET_SCRATCH`, 64b `rdcycle` |

---

## 3. Portable FPGA & 2 × Sipeed Tang Primer 25K Support

### Vendor-Agnostic Single-Binary Portability
Nucleus ships both **Tang Primer 25K** top-level RTL and **Generic Wishbone B4 / AMBA AXI4-Lite** wrappers (`top_generic_wb.sv`, `top_generic_axi.sv`). Plasma RTOS reads `SYSCTRL.CLK_FREQ_HZ` and `SYSCTRL.SOC_CAPABILITY` (`0x4E31` `"N1"`) in `crt0.s` to adapt UART baud divisors, Watchdog timers, and `__kernel_stack_top` (`64 KB` generic FPGA floor vs `96 KB` Tang Primer 25K TCM) dynamically without recompiling.

All multi-module MS32 images fit cleanly in `13–14 / 56` Gowin GW5A `18-Kbit` B-SRAMs (`25.0 KB – 27.2 KB`), leaving **`69+ KB`** free on `96 KB` TCM and **`37+ KB`** free on `64 KB` generic FPGA configurations:

| Built Application | Image Footprint | GW5A B-SRAMs | Verified Capabilities |
| :--- | :---: | :---: | :--- |
| [`plasma_rtos_demo`](file:///home/utkarsh/plasma/apps/plasma_rtos_demo/app_main.s) | `26,132 B` | `13 / 56` | MPU Region 6 trap, `Zfx ACC64` preemption safety, `DOT16`, `AMOADD`, WFI, CRC-32 |
| [`plasma_dual_hil`](file:///home/utkarsh/plasma/apps/plasma_dual_hil/app_dual_hil.s) | `25,032 B` | `13 / 56` | Dual-Board `0 <-> 1` 4-word `HIL_LINK` (`0x504C` + seq + payload + IEEE CRC-32) over `IRQ7` |
| [`plasma_fpu_lazy`](file:///home/utkarsh/plasma/apps/plasma_fpu_lazy/app_fpu_lazy.s) | `25,480 B` | `13 / 56` | Lazy `PSW.FPU_EN` trap & zero-overhead integer task switching (`f0..f31` + `FCSR`) |
| [`plasma_industrial_suite`](file:///home/utkarsh/plasma/apps/plasma_industrial_suite/app_industrial.s) | `27,152 B` | `14 / 56` | Self-healing `TASK_FLAG_RESTART`, Guard Page quarantine, `LR/SC` Mutex + Ring, Canary HWM, Black-Box `RESET_SCRATCH`, Stage-0 Boot ROM cold boot |

### Bitstream-Protected `8 MB` SPI NOR Flash Layout (`plasma_flash_kv.c`)
Plasma guarantees FPGA configuration safety by rejecting (`PLASMA_ERR_PERM`) any RTOS erase or program request below `0x400000`:
- `0x000000 .. 0x1FFFFF` (`0x3000_0000`): Nucleus FPGA `.fs` Bitstream (**Write-Protected**)
- `0x200000 .. 0x2FFFFF` (`0x3020_0000`): Primary `MS32X` Boot Slot (**Write-Protected**)
- `0x300000 .. 0x3FFFFF` (`0x3030_0000`): Golden Recovery `MS32X` Slot (**Write-Protected**)
- `0x400000 .. 0x7FFFFF` (`0x3040_0000`): Dual-Bank Fail-Safe `KV32` Config Sectors + User Data (**RTOS R/W**)

See [`docs/PORTING_AND_FPGA_HIL_GUIDE.md`](file:///home/utkarsh/plasma/docs/PORTING_AND_FPGA_HIL_GUIDE.md) for `openFPGALoader` flashing steps and safe PMOD1 crossed `HIL_LINK` wiring across 2 × Tang Primer 25K Dock boards.

---

## 4. Quick Start: Sync, Build & Verify

```bash
cd /home/utkarsh/plasma

# 1. Sync ISA & SoC contracts directly from Manuscript-32 and Nucleus
make sync

# 2. Build all MS32 applications (.elf, .ms32x, .hex, .word.hex, .mi)
make build

# 3. Compile C99 target kernel + drivers strictly (-Wall -Wextra -Werror) & run ASan/UBSan suite
make c_check
make c_test

# 4. Run full multi-tier Python + ISS + Nucleus Boot ROM + Dual-Board HIL verification suite
pytest -v

# 5. Pre-flight GitHub publish check (verifies governance, tests, and .gitignore hygiene)
python3 push_to_github.py --dry-run
```

---

## 5. Repository Layout & Technical Manuals

| Path | Contents |
| :--- | :--- |
| [`arch/ms32/`](file:///home/utkarsh/plasma/arch/ms32/boot/crt0.s) | `crt0.s`, `trap_entry.s` (`144 B` frame + Lazy FPU), `arch_context.c`, auto-synced headers |
| [`arch/host_sim/`](file:///home/utkarsh/plasma/arch/host_sim/plasma_host_hal.c) | Native C99 Nucleus hardware model (`MPU`, `W25Q64` NOR Flash, `I2C0`, `DMA0`, `WDT`, `CRC`, `HIL`) |
| [`kernel/asm/`](file:///home/utkarsh/plasma/kernel/asm/plasma_sched.s) | Native MS32 kernel: `O(1) CLZ` 16-TCB scheduler, `MPU`, `SYSCALL 0..14`, `LR/SC` sync, SoC drivers |
| [`kernel/src/`](file:///home/utkarsh/plasma/kernel/src/plasma_sched.c) | C99 kernel (`sched`, `task`, `mpu`, `sync` PI-mutex, `mem` slab, `timer`, `event`, `health`, `diag`, `hil_ipc`) |
| [`drivers/`](file:///home/utkarsh/plasma/drivers/plasma_flash_kv.c) | `UART0`, `WDT/PWM`, `GPIO/CRC/TRNG`, `HIL_LINK`, Bitstream-Safe `SPI0` NOR Flash + `KV32`, `I2C0`, `DMA0`, `SDRAM` |
| [`services/shell/`](file:///home/utkarsh/plasma/services/shell/plasma_shell.c) | Interactive serial telemetry & diagnostic shell (`psh`) |
| [`boards/`](file:///home/utkarsh/plasma/boards/tang_primer_25k/board_config.h) | Board configs for `tang_primer_25k` (`96 KB` TCM) and `generic_fpga` (`64 KB` floor) |
| [`apps/`](file:///home/utkarsh/plasma/apps/plasma_industrial_suite/app_industrial.s) | `plasma_rtos_demo`, `plasma_dual_hil`, `plasma_fpu_lazy`, and `plasma_industrial_suite` |
| [`tests/`](file:///home/utkarsh/plasma/tests/test_rtos_ms32_simulation.py) | C99 ASan/UBSan 10-suite harness, MS32/Boot ROM/Dual-Board ISS tests, contract & governance gates |
| [`docs/`](file:///home/utkarsh/plasma/docs/ARCHITECTURE_AND_ECOSYSTEM.md) | Detailed manuals: [Architecture](file:///home/utkarsh/plasma/docs/ARCHITECTURE_AND_ECOSYSTEM.md), [Kernel & MPU](file:///home/utkarsh/plasma/docs/KERNEL_AND_MPU_DESIGN.md), [Drivers & Middleware](file:///home/utkarsh/plasma/docs/DRIVER_AND_MIDDLEWARE_MANUAL.md), [FPGA/HIL Porting](file:///home/utkarsh/plasma/docs/PORTING_AND_FPGA_HIL_GUIDE.md), [Verification Plan](file:///home/utkarsh/plasma/docs/VERIFICATION_PLAN.md) |
| [`push_to_github.py`](file:///home/utkarsh/plasma/push_to_github.py) | Automated pre-flight verification & GitHub publishing script |
