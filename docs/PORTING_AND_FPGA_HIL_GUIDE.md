# Plasma RTOS — Portable FPGA & 2 × Sipeed Tang Primer 25K Bring-Up Guide

Plasma RTOS (`v0.2.0-industrial`) runs unmodified across **any FPGA board** hosting the Nucleus single-chip CPU SoC (via **Wishbone B4** or **AMBA AXI4-Lite** bridges) while providing hardware-verified memory layouts, SPI NOR KV partitioning, and Dual-Board Hardware-in-the-Loop (HIL) workflows for **2 × Sipeed Tang Primer 25K Dock (`GW5A-LV25MG121`)**.

---

## 1. Running on Any FPGA Board (Vendor-Agnostic Portability)

Nucleus exports `top_generic_wb.sv` (Wishbone B4 Master) and `top_generic_axi.sv` (AMBA AXI4-Lite Master) for AMD/Xilinx Artix-7 & Zynq, Lattice ECP5 & iCE40, and Intel Cyclone FPGAs. Plasma achieves **zero-recompile binary portability** across FPGA fabric families, clock rates, and BRAM budgets:

1. **Dynamic Clock Discovery (`SYSCTRL.CLK_FREQ_HZ @ 0xF000_F004`):**
   [`arch/ms32/boot/crt0.s`](file:///home/utkarsh/plasma/arch/ms32/boot/crt0.s) and [`drivers/plasma_uart_drv.c`](file:///home/utkarsh/plasma/drivers/plasma_uart_drv.c) compute `UART0_BAUD_DIV = clk_hz / 115200` and Watchdog timers dynamically at cold boot instead of hardcoding `50 MHz`.
2. **Dynamic TCM Ceiling Scaling (`SYSCTRL.SOC_CAPABILITY @ 0xF000_F010`):**
   `crt0.s` verifies the `"N1"` signature (`0x4E31`), extracts `TCM_KB = cap[5:0] * 4`, and clamps `__kernel_stack_top` automatically (`64 KB` generic floor vs `96 KB` Tang Primer 25K).
3. **Compact Single-Image Footprint (`~25–27 KB` for Full 16-Task Industrial Image):**
   - `plasma_dual_hil`: `25,032 B` (`13/56` GW5A B-SRAMs)
   - `plasma_fpu_lazy`: `25,480 B` (`13/56` GW5A B-SRAMs)
   - `plasma_rtos_demo`: `26,132 B` (`13/56` GW5A B-SRAMs)
   - `plasma_industrial_suite`: `27,152 B` (`14/56` GW5A B-SRAMs)
   Every binary leaves **`69+ KB` free on `96 KB` Tang Primer 25K TCM** and **`37+ KB` free even on `64 KB` generic FPGA floors**.
4. **Board Support Configs (`boards/`):**
   - [`boards/generic_fpga/board_config.h`](file:///home/utkarsh/plasma/boards/generic_fpga/board_config.h): Conservative `64 KB` TCM floor + Wishbone/AXI4-Lite external expansion (`0xE000_0000`, `0xF001_0000+`).
   - [`boards/tang_primer_25k/board_config.h`](file:///home/utkarsh/plasma/boards/tang_primer_25k/board_config.h): Full `96 KB` TCM (`0x1000_0000..0x1001_7FFF`), `8 MB` Winbond `W25Q64` SPI NOR slots, `32 MB` SDRAM (`0x2000_0000`), `PWM0` LED heartbeat, and PMOD1 `HIL_LINK`.

---

## 2. Deploying Plasma RTOS onto 2 × Sipeed Tang Primer 25K Dock

### Step 1: Sync ISA/SoC Contracts & Build All Multi-Module MS32 Images
```bash
python3 scripts/sync_contracts.py
python3 scripts/build_rtos.py --app all
```
Generated targets in `build/<app>/`:
- `*.ms32x`: IEEE 802.3 CRC-32 authenticated image for **Nucleus Stage-0 Boot ROM** (`0x3020_0000`)
- `*.elf`: `ELF32` (`EM_MANUSCRIPT = 0x4D53`) for `ManuscriptSimulator`, Verilator, and GDB RSP
- `*.hex` / `*.word.hex` / `*.mi`: Direct memory initialization files for Gowin EDA & RTL sims

### Step 2: `8 MB` SPI NOR Flash Bitstream-Protected Partition Table
Never overwrite offset `0x000000` (where Gowin stores the FPGA `.fs` bitstream)! Both [`include/plasma_flash_kv.h`](file:///home/utkarsh/plasma/include/plasma_flash_kv.h) and [`drivers/plasma_flash_kv.c`](file:///home/utkarsh/plasma/drivers/plasma_flash_kv.c) hard-reject any RTOS Flash erase/write below `0x400000` (`PLASMA_ERR_PERM`):

| Flash Offset | CPU XIP Address | Ownership & Hardware Protection |
| :---: | :---: | :--- |
| `0x000000 .. 0x1FFFFF` (`2 MB`) | `0x3000_0000` | Nucleus SoC FPGA Bitstream (`.fs` from `/home/utkarsh/nucleus`) — **SW Write Protected** |
| **`0x200000 .. 0x2FFFFF`** (`1 MB`) | **`0x3020_0000`** | **Primary Plasma RTOS Boot Slot** (`plasma_industrial_suite.ms32x` / `plasma_dual_hil.ms32x`) |
| **`0x300000 .. 0x3FFFFF`** (`1 MB`) | **`0x3030_0000`** | **Golden Recovery Slot** (Boot ROM fallback if primary CRC-32 fails) |
| **`0x400000 .. 0x7FFFFF`** (`4 MB`) | **`0x3040_0000`** | **RTOS User RW Storage & Dual-Bank `KV32` Config Sectors** |

```bash
# Flash Nucleus bitstream + Primary Plasma image + Recovery image onto Tang Primer 25K Dock
openFPGALoader -b tangprimer25k /home/utkarsh/nucleus/impl/pnr/nucleus.fs
openFPGALoader -b tangprimer25k --external-flash -o 0x200000 build/plasma_dual_hil/plasma_dual_hil.ms32x
openFPGALoader -b tangprimer25k --external-flash -o 0x300000 build/plasma_industrial_suite/plasma_industrial_suite.ms32x
```

### Step 3: Dual-Board PMOD1 `HIL_LINK` Electrical & ProtocolBring-Up
1. **Board Identity Straps (`F10`, `PULL_MODE=DOWN`):**
   - Board #0 pin `F10` -> `GND` (`SYSCTRL.BOARD_ID = 0` — Cluster Initiator).
   - Board #1 pin `F10` -> `3.3V` (`SYSCTRL.BOARD_ID = 1` — Cluster Responder).
2. **Crossed PMOD1 `HIL_LINK` Cable:**
   - Board #0 TX (`G11, B11, D10, D11, G10, B10`) -> Board #1 RX (`J11, C10, A10, A11, J10, E10`).
   - Board #1 TX -> Board #0 RX symmetrically.

> [!CAUTION]
> **Critical Electrical Safety Warning:** Connect **common `GND` ONLY** between the two Sipeed Tang Primer 25K Dock boards. **NEVER connect the two `3.3V` power pins together** while both boards are powered from separate USB-C hosts.

3. **Framed CRC-32 Cluster IPC Over `IRQ7`:**
   Identical `app_dual_hil.s` ELF/MS32X images boot on both boards, exchange 4-word frames (`[0x0100504C / 0x0201504C, seq=1, payload, IEEE_CRC32]`) across `HIL_LINK` CDC RX/TX FIFOs inside unprivileged MPU User tasks, verify CRC-32 via `SYS_CRC32`, and report:
   - Board #0: `[PLASMA-HIL] Board #0 User MPU Task received CRC32-verified PONG via IRQ7 -> PASS`
   - Board #1: `[PLASMA-HIL] Board #1 User MPU Task replied CRC32-verified PONG via IRQ7 -> PASS`
