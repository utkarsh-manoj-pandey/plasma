# Plasma RTOS — Deep Vertical Architecture & Tri-Repo Ecosystem Guide

**Ecosystem Stack:**
1. **Manuscript-32 (`MS32`) ISA & Toolchain** ([/home/utkarsh/manuscript](file:///home/utkarsh/manuscript)) — `Apache-2.0`
2. **Nucleus 32-bit Single-Chip CPU SoC** ([/home/utkarsh/nucleus](file:///home/utkarsh/nucleus)) — `Apache-2.0 WITH SHL-2.1`
3. **Plasma Real-Time Operating System** ([/home/utkarsh/plasma](file:///home/utkarsh/plasma)) — `Apache-2.0`

---

## 1. End-to-End Hardware/Software Vertical Co-Design

Most real-time kernels are retrofitted onto off-the-shelf cores, inheriting compromises such as power-of-two MPU alignment waste, software interrupt-prioritization loops, or slow trap prologue stack checks. **Manuscript-32**, **Nucleus**, and **Plasma** were co-designed from bit `0` of the opcode map upward as one unified single-chip computer system:

```text
+=============================================================================================+
| [LAYER 1] /home/utkarsh/manuscript  (ISA Specification & Golden Reference — Apache-2.0)     |
|   spec/ms32_isa.json: MS32 v1.0.0 (ISA_ID=0x4D530100, 146 Insns, 58 CSRs, 12 Exceptions)    |
|        │                                                                                    |
|        ├──► Nucleus RTL  : ms32_isa_pkg.sv, ms32_decoder_ref.sv, ms32_decoder_sva.svh       |
|        ├──► Build Tools  : manuscript asm, ms32-ld Linker, ELF32 / MS32X / Gowin .mi        |
|        └──► Plasma C/ASM : ms32_csr.h, ms32_abi.h, ms32_intrinsics.h, ms32_equ.inc, .ld     |
+=============================================================================================+
                                              │
                                              ▼
+=============================================================================================+
| [LAYER 2] /home/utkarsh/nucleus     (Single-Chip CPU SoC — Apache-2.0 WITH SHL-2.1)         |
|   5-Stage Scalar Pipeline (IF->ID->EX->MEM->WB) w/ Zero-Mux Slices & Strict 2R1W Regfile    |
|   PSW.AUTO_SP HW Swap + 8-Region 256B MPU w/ LOCK + 32-Line CLIC + 64b TIMECMP + WFI       |
|   4x 18x18 DSP Zfx ACC64 + Optional IEEE-754 FPU + 16KB CRC-32 Boot ROM + 64/96KB TCM      |
|   11 Integrated Peripherals + Wishbone B4 / AMBA AXI4-Lite Multi-FPGA Wrapper Bridges       |
|        │                                                                                    |
|        └──► Plasma Sync  : nucleus_mmap.h, nucleus_hal.h, Stage-0 MS32X XIP -> ITCM ABI     |
+=============================================================================================+
                                              │
                                              ▼
+=============================================================================================+
| [LAYER 3] /home/utkarsh/plasma      (Industrial Hard RTOS v0.2.0 — Apache-2.0)              |
|   crt0.s (SYSCTRL Dynamic Discovery) -> 144B Frame + Lazy FPU Pool (16 tasks) ->            |
|   O(1) CLZ 32-Priority Scheduler -> Self-Healing & Guard-Page MPU Isolation ->              |
|   PI LR/SC Mutexes + Event Groups + SW Timers + WDT Black-Box + Bitstream-Safe Flash KV ->  |
|   Async DMA0 + I2C0 + Framed CRC-32 Dual-Board PMOD HIL_LINK IPC + Interactive `psh` Shell  |
+=============================================================================================+
```

---

## 2. Exact Silicon-to-RTOS Dependency Matrix

Every subsystem inside **Plasma RTOS** exploits deterministic hardware inside **Nucleus SoC** defined formally in **Manuscript-32**:

| Plasma RTOS Mechanism | Manuscript-32 ISA Primitive | Nucleus Silicon Implementation | Verified System Benefit |
| :--- | :--- | :--- | :--- |
| **O(1) Task Dispatch** | `clz rd, rs1` (`B` ext, `0x03`) | `ms32_alu_shift.sv` (1-cycle combinational) | Constant `O(1)` highest ready lookup (`31 - clz(bitmap)`) independent of task count |
| **Corruption-Proof Traps** | `PSW.AUTO_SP`, `CSR_KSP`, `CSR_USP` | `ms32_regfile.sv` + `ms32_core.sv` WB swap | User `sp` corruption can never fault or hijack Kernel trap entry (`KSP`) |
| **Arbitrary 256B Memory Sandboxes** | `mpu_base0..7`, `mpu_limit0..7`, `mpu.inv` | `ms32_mpu.sv` (8 parallel 24-bit comparators) | Byte-tight `256 B` Base+Limit protection (no wasteful `2^N` internal fragmentation) |
| **Hardware Stack Overflow Guards** | Region `3` (Dyn) overriding Region `6` (`LOCK`) | Priority-encoded `0` (highest) to `7` (lowest) | Bottom `256 B` of every task stack is Kernel-only -> overflows trap deterministically |
| **Zero-Overhead PendSV Deferral** | `IRQ_PEND[1]` (`IRQ_SW`) + `IRQ_PRIO0..3` | `ms32_clic.sv` (32-line dynamic priority arbiter) | Setting `IRQ_SW` at prio `1` automatically tail-chains after all HW ISRs complete |
| **Bounded Interrupt Masking** | `PSW.PRIO_THRESH` (`PSW[11:8]`) | `ms32_clic.sv` (`prio > PRIO_THRESH`) | Critical sections mask kernel IRQs `<= 5` while leaving `IRQ8` WDT (`15`) unmasked |
| **Tickless Pipeline Sleep** | `TIME`/`TIMECMP` (64b) + `wfi` | `ms32_clic.sv` + `ms32_core.sv` `wfi_sleep_q` | CPU halts fetch clock until exact next task or software-timer deadline |
| **Preemption-Safe DSP Math** | `macc`/`msub`/`dot16` + `mfacclo`/`mfacchi` | `ms32_mul_dsp.sv` (64b `ACC` + `4x 18x18` MAC) | 144-byte `CTX_FRAME` preserves `ACC_LO`/`ACC_HI` cleanly across interrupts |
| **Zero-Tax Integer Contexts** | `PSW.FPU_EN` + `EXC_ILLEGAL_INSTR (2)` | `ms32_fpu.sv` (`ENABLE_FPU=1`) | Integer tasks pay `0` cycles for FPU save/restore; lazy pool owns `16 × 136 B` |
| **DMA-Coherent Lock-Free Sync** | `lr.w.aq`, `sc.w.rl`, `amoswap.w`, `amoadd.w` | `ms32_core.sv` reservation + `DMA0` bus snoop | Atomic mutexes, ring queues, and PI priority elevation stay coherent during DMA bursts |
| **CRC-Authenticated Cold Boot** | `MS32X` header (`0x3233534D`) in Flash -> ITCM | `boot_rom_stage0.s` (`16 KB` B-SRAM) | Verifies IEEE 802.3 CRC-32, ITCM `[0x1000_0000..0x1001_8000]` bounds, fences & jumps |
| **Hardware Black-Box Telemetry** | `SYSCTRL.RESET_CAUSE` & `RESET_SCRATCH` | `periph_sysctrl.sv` (`0xF000_F008` / `0x18`) | Survives both soft & Watchdog resets to expose pre-crash `task_id` and `ecause` |
| **Cluster Dual-Board IPC** | `HIL_LINK` (`0xF000_8000`) + `IRQ7` | `periph_hil_link.sv` (crossed PMOD CDC) | Framed `4`-word CRC-32 packet transport across 2 × Tang Primer 25K boards |

---

## 3. Unified Single-Chip SoC Memory & Peripheral Architecture

Plasma maps cleanly onto Nucleus's unified `32-bit` physical address space (and links cleanly across both direct ROM+RAM FPGA images and relocated XIP-to-ITCM production boots):

| Address Range | Size | Hardware Target | Plasma RTOS Mapping & MPU Governance |
| :--- | :--- | :--- | :--- |
| `0x0000_0000 .. 0x0000_FFFF` | `64 KB` Window (`16 KB` ROM) | Stage-0 Boot ROM | Slot `0x0000_0000..0x0000_00FF` guarded by **MPU Region 0 (`R`, `LOCK`)** as Null-Pointer Trap |
| `0x1000_0000 .. 0x1001_7FFF` | `96 KB` (or `64 KB` generic) | Single-Cycle Dual-Port TCM SRAM | Relocated RTOS `.vectors`, `.text`, `.rodata` (`Region 1 USER R|X`), `.data`/`.bss` (`Region 6 KERNEL`), dynamic User Stacks (`Region 3`) & Shared IPC (`Region 5`) |
| `0x2000_0000 .. 0x23FF_FFFF` | Up to `64 MB` (`32 MB` Tang Dock) | External SDRAM Controller | Granted on demand via **MPU Region 7 (`USER R|W|CACHE`)** when `SOC_CAPABILITY[7]==1` |
| `0x3000_0000 .. 0x307F_FFFF` | `8 MB` XIP Flash Window | Winbond `W25Q64` SPI NOR (`SPI0`) | `0..2M` Bitstream, `2..4M` Primary/Recovery `MS32X`, **`>= 4M` KV Store** (enforced in SW) |
| `0xE000_0000 .. 0xEFFF_FFFF` | `256 MB` | Generic FPGA Wishbone/AXI External | Custom FPGA accelerators mapped dynamically via **Region 7** |
| `0xF000_0000 .. 0xFFFF_FFFF` | `256 MB` | Integrated Nucleus MMIO Fabric | **MPU Region 2 (`KERNEL R|W LOCK`)** — `UART0` (`+0x0000`), `GPIO` (`+0x1000`), `SPI0` (`+0x2000`), `I2C0` (`+0x3000`), `DMA0` (`+0x4000`), `WDT` (`+0x5000`), `PWM0` (`+0x6000`), `CRC_TRNG` (`+0x7000`), `HIL_LINK` (`+0x8000`), `SYSCTRL` (`+0xF000`) |

---

## 4. Pipeline Constraints & Zero-Drift Contract Workflow

### Core Pipeline Invariants Respected by Plasma
- **Strict `2R1W` Register File (`ms32_regfile.sv`):** Every Manuscript-32 instruction reads at most `2` GPRs (`rs1`, `rs2`) and writes at most `1` (`rd`), fitting distributed FPGA S-SRAM LUTRAM without multi-port mux explosion. Context saves use linear `lw`/`sw` sequences into the `144 B` frame.
- **Load-Use Hazard & `mfacchi`/`mfacclo` Interlocks:** `ms32_core.sv` resolves EX-to-EX forwarding and stalls cleanly; `trap_entry.s` places `mfacclo`/`mfacchi` stores seamlessly without special-case NOP storms.
- **Immediate Encoding Safety:** All assembly bitwise masks use `uimm16` `[0..65535]`; `256 B` / `16 B` alignments use paired `srli`/`slli` shifts rather than negative immediates on `andi`.

### Automated Single-Source Contract Sync ([`scripts/sync_contracts.py`](file:///home/utkarsh/plasma/scripts/sync_contracts.py))
Running `make sync` regenerates every architectural contract header inside `arch/ms32/include/` directly from `/home/utkarsh/manuscript` and `/home/utkarsh/nucleus`:
- `ms32_csr.h`, `ms32_abi.h`, `ms32_intrinsics.h`, `nucleus_tang_primer_25k.ld` — generated via `manuscript.codegen`
- `ms32_equ.inc` — derived directly from `spec/ms32_isa.json` for pure Manuscript assembler files
- `nucleus_mmap.h`, `nucleus_hal.h` — byte-for-byte synchronized against `/home/utkarsh/nucleus/sw/` and enforced on every `pytest` run.
