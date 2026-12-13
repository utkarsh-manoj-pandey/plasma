# Plasma RTOS — Development Progress & Industrial Engineering Roadmap

**Current Release Baseline:** `v0.2.0-industrial` (`PLASMA_MAX_TASKS = 16`, `PLASMA_MAX_TIMERS = 16`)
**Last Updated:** Architecture, Kernel, Services, Drivers, Diagnostics, Shell, Verification & Full Documentation Synchronized

---

## Summary Status Matrix

| Workstream | Phase | Status | Verification Evidence |
| :--- | :---: | :---: | :--- |
| Governance, Licensing & Sync Pipeline | `P0` | **Completed** | `Apache-2.0` `LICENSE`, `NOTICE`, `.gitignore`, CI, `sync_contracts.py` verified |
| Native MS32 Boot, Trap & Lazy FPU | `P1` | **Completed** | `crt0.s` dynamic `SYSCTRL`, `trap_entry.s` `144 B` frame, `16`-slot FPU pool, ISS verified |
| O(1) CLZ Kernel, Self-Healing MPU & Guard Pages | `P2` | **Completed** | `16` × `64 B` TCBs, `256 B` stack guards + `0xA55AA55A` canary, self-healing `TASK_FLAG_RESTART` |
| C99 Kernel, Services, Drivers & `psh` Shell | `P3` | **Completed** | `17` C99 files warning-free (`-Werror`); `10/10` ASan/UBSan C99 suites passing |
| Multi-Board HIL, Stage-0 Boot ROM & Industrial Suite | `P4` | **Completed** | `6/6` MS32 simulation tests pass (`app_industrial.s`, `boot_rom_stage0.s`, CRC-32 `HIL_LINK`) |
| Technical Manuals, README & Progress Docs | `P5` | **Completed** | `README.md`, `PROGRESS.md`, and 5 detailed manuals in `docs/` updated & verified |
| C Compiler Target Linkage (`ms32-elf-gcc`) | `C2` | **Remaining** | Blocked upstream on Manuscript `Phase A2.3` C compiler backend |
| Verilator RTL Cosimulation (`tb_nucleus_soc.sv`) | `C3` | **Remaining** | Pending `verilator` / `iverilog` / `yosys` installation on host workstation |
| Physical 2 × Tang Primer 25K Silicon Bring-Up | `C4` | **Remaining** | Ready for `openFPGALoader` flashing & PMOD1 crossed `HIL_LINK` hardware test |

---

## Completed Deliverables (Verified on Host)

### 1. Ecosystem Sync & Open-Source Governance
- [x] Decided & documented tri-repo licensing (`Apache-2.0` for `manuscript` & `plasma`, `Apache-2.0 WITH SHL-2.1` for `nucleus`) with matching [`LICENSE`](file:///home/utkarsh/plasma/LICENSE), [`NOTICE`](file:///home/utkarsh/plasma/NOTICE), [`.gitignore`](file:///home/utkarsh/plasma/.gitignore), and GitHub Actions workflow [`.github/workflows/ci.yml`](file:///home/utkarsh/plasma/.github/workflows/ci.yml).
- [x] Implemented [`scripts/sync_contracts.py`](file:///home/utkarsh/plasma/scripts/sync_contracts.py) pulling golden ISA CSRs/ABIs/intrinsics/linker scripts from `/home/utkarsh/manuscript`, SoC MMIO/HAL definitions from `/home/utkarsh/nucleus`, and generating `arch/ms32/include/ms32_equ.inc` automatically.
- [x] Implemented [`push_to_github.py`](file:///home/utkarsh/plasma/push_to_github.py) with required-deliverable audit, `.gitignore` hygiene checks against `build/`/`.elf`/`.ms32x`/`.fs`/`.vcd`, automated `pytest` gate, and `gh` CLI publish workflow.

### 2. Native MS32 Assembly Microkernel & Syscall Surface (`v0.2.0`)
- [x] [`arch/ms32/boot/crt0.s`](file:///home/utkarsh/plasma/arch/ms32/boot/crt0.s): `256 B` aligned `.vectors`, dynamic `SYSCTRL.SOC_CAPABILITY` (`0x4E31`) TCM stack scaling (`64 KB` vs `96 KB`), dynamic `CLK_FREQ_HZ` UART baud config, and CLIC priority setup (`WDT=15 > HIL=8 > DMA0=7 > Periph=6 > UART0=5 > Timer=4 > SW=1`).
- [x] [`arch/ms32/trap_entry.s`](file:///home/utkarsh/plasma/arch/ms32/trap_entry.s): `AUTO_SP_SWAP` protection, canonical `144 B` `MS32-EABI` frame (including `Zfx ACC_LO`/`ACC_HI`), and `16`-slot lazy `PSW.FPU_EN` save/restore handler.
- [x] [`kernel/asm/plasma_sched.s`](file:///home/utkarsh/plasma/kernel/asm/plasma_sched.s): Expanded to **`16` × `64 B` TCBs**, `384 B` per-task kernel stacks, `512 B` User stacks (`256 B` Guard + `256 B` RW active page painted with `0xA55AA55A`), self-healing fault recovery (`TASK_FLAG_RESTART`), `plasma_diag_current_ustack_used`, round-robin rotation, context-switch counters, and tickless `WFI` Idle.
- [x] [`kernel/asm/plasma_mpu.s`](file:///home/utkarsh/plasma/kernel/asm/plasma_mpu.s): Static locked Regions `0, 1, 2, 6`, dynamic Regions `3, 4, 5, 7`, hardware fault isolation telemetry, and black-box `0xB000_0000 | (task_id << 8) | ecause` persistence into `SYSCTRL.RESET_SCRATCH`.
- [x] [`kernel/asm/plasma_syscall.s`](file:///home/utkarsh/plasma/kernel/asm/plasma_syscall.s): Full **15-syscall ABI (`0..14`)** including `SYS_GET_STATS` (`11`), `SYS_STACK_USED` (`12`), `SYS_BLACKBOX_INFO` (`13`), and 64-bit `SYS_GET_CYCLES` (`14`).
- [x] [`kernel/asm/plasma_sync.s`](file:///home/utkarsh/plasma/kernel/asm/plasma_sync.s) & [`kernel/asm/plasma_drivers.s`](file:///home/utkarsh/plasma/kernel/asm/plasma_drivers.s): `LR.W`/`SC.W` mutexes, `AMOSWAP.W`/`AMOADD.W` ring queues, UART0, PWM heartbeat, Windowed WDT kick & prewarn ISR, HW/SW IEEE CRC-32, TRNG read, blocking DMA0 copy, and IRQ7 `HIL_LINK`.

### 3. Industrial C99 Kernel, Drivers, Storage, Health & Diagnostics
- [x] Core C99 kernel: [`plasma_sched.c`](file:///home/utkarsh/plasma/kernel/src/plasma_sched.c), [`plasma_task.c`](file:///home/utkarsh/plasma/kernel/src/plasma_task.c), [`plasma_mpu.c`](file:///home/utkarsh/plasma/kernel/src/plasma_mpu.c), [`plasma_sync.c`](file:///home/utkarsh/plasma/kernel/src/plasma_sync.c) (Priority-Inheritance mutexes, semaphores, ring queues), [`plasma_mem.c`](file:///home/utkarsh/plasma/kernel/src/plasma_mem.c) (`O(1)` 64-block slab pool), [`plasma_hil_ipc.c`](file:///home/utkarsh/plasma/kernel/src/plasma_hil_ipc.c).
- [x] New v0.2 kernel services: [`plasma_timer.c`](file:///home/utkarsh/plasma/kernel/src/plasma_timer.c) (16 software timers + tickless deadline integration), [`plasma_event.c`](file:///home/utkarsh/plasma/kernel/src/plasma_event.c) (`OR`/`AND`/`AUTO_CLEAR` event groups), [`plasma_health.c`](file:///home/utkarsh/plasma/kernel/src/plasma_health.c) (multi-task WDT supervisor & `RESET_SCRATCH` black-box recovery), [`plasma_diag.c`](file:///home/utkarsh/plasma/kernel/src/plasma_diag.c) (`0xA55AA55A` stack canary HWM & `CYCLE`/`INSTRET` IPC stats).
- [x] New v0.2 drivers & interactive shell: [`plasma_flash_kv.c`](file:///home/utkarsh/plasma/drivers/plasma_flash_kv.c) (`8 MB` SPI NOR driver refusing writes `< 0x400000` + dual-bank CRC-32 `KV32` store), [`plasma_bus_drv.c`](file:///home/utkarsh/plasma/drivers/plasma_bus_drv.c) (SPI0, I2C0 master + scanner, Async DMA0 IRQ6, SDRAM Region 7 grant), [`services/shell/plasma_shell.c`](file:///home/utkarsh/plasma/services/shell/plasma_shell.c) (`psh` interactive CLI).
- [x] Full Host HAL simulation (`arch/host_sim/`) modeling Nucleus CSRs, `W25Q64` NOR Flash FSM, I2C slave (`0x50`), Async DMA0 IRQ6, WDT reset scratch preservation, and UART RX injection; all **17 C99 modules** pass `-std=c99 -Wall -Wextra -Werror` and **10/10 ASan/UBSan C99 test suites**.

### 4. End-to-End MS32 Simulation Applications & Verification
- [x] [`apps/plasma_rtos_demo/app_main.s`](file:///home/utkarsh/plasma/apps/plasma_rtos_demo/app_main.s) (`26,132 B`): Direct + Stage-0 Boot ROM cold boot, MPU quarantine, `Zfx ACC64`/`DOT16`, `AMOADD`, WFI, CRC-32.
- [x] [`apps/plasma_dual_hil/app_dual_hil.s`](file:///home/utkarsh/plasma/apps/plasma_dual_hil/app_dual_hil.s) (`25,032 B`): Upgraded to 4-word **CRC32-verified framed RPC** (`0x504C`, seq, payload, CRC-32) between `Board #0` and `Board #1` over `IRQ7`.
- [x] [`apps/plasma_fpu_lazy/app_fpu_lazy.s`](file:///home/utkarsh/plasma/apps/plasma_fpu_lazy/app_fpu_lazy.s) (`25,480 B`): Lazy `PSW.FPU_EN` floating-point context switch verification.
- [x] [`apps/plasma_industrial_suite/app_industrial.s`](file:///home/utkarsh/plasma/apps/plasma_industrial_suite/app_industrial.s) (`27,152 B`): Self-healing `TASK_FLAG_RESTART`, Stack Guard quarantine, `Zfx` + `LR/SC` + Ring + `AMOADD`, Canary HWM, Black-Box `RESET_SCRATCH`, verified both via direct ELF and Nucleus Stage-0 Boot ROM (`0x3020_0000 -> ITCM`).

---

## Remaining Engineering Roadmap (Future Phases)

### Phase C2 — Native C99 / Mixed-C ELF Linkage on Manuscript-32 Target
- [ ] **Upstream Toolchain Dependency:** Connect `kernel/src/*.c`, `drivers/*.c`, `services/shell/plasma_shell.c`, and [`arch/ms32/arch_context.c`](file:///home/utkarsh/plasma/arch/ms32/arch_context.c) to native MS32 ELF object linkage once Manuscript completes its C compiler backend (`Phase A2.3`).
- [ ] Add mixed C + ASM user-space application linking (`build_rtos.py` C object pipeline) exercising the C99 `psh` shell and Dual-Bank `KV32` flash store natively inside `ManuscriptSimulator` & Nucleus RTL.

### Phase C3 — Nucleus RTL Cosimulation (Verilator / Icarus Verilog / SymbiYosys)
- [ ] Run built `build/*/*.elf` and `*.hex` images on Nucleus RTL testbenches (`tb_nucleus_soc.sv`, `tb_dual_board_hil.sv`) once EDA tools are installed.
- [ ] Measure exact hardware gate-level IRQ latency (`TIMECMP` -> `IRQ_SW` context switch cycle count), DMA0 bus snoop hazard stress under heavy `LR.W`/`SC.W` mutex contention, and `Zfx` / `FPU` timing closure on GW5A.

### Phase C4 — Physical 2 × Sipeed Tang Primer 25K Silicon Bring-Up & Any-FPGA CI
- [ ] Synthesize Nucleus `.fs` bitstream in Gowin EDA, flash Plasma `.ms32x` primary (`0x200000`) & recovery (`0x300000`) images onto both **Sipeed Tang Primer 25K Dock** boards via `openFPGALoader`.
- [ ] Verify physical PMOD1 crossed `HIL_LINK` cable communication (`Board #0 <-> Board #1` common `GND`), `psh` interactive shell over USB-C UART (`115200 8N1`), live `KV32` persistence across power cycles, and `WDT` brownout recovery.
- [ ] Validate `boards/generic_fpga/` Wishbone B4 & AXI4-Lite portability on at least one secondary FPGA family (Artix-7 / ECP5).
