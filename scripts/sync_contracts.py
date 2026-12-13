#!/usr/bin/env python3
"""Synchronize MS32 ISA and Nucleus SoC hardware contracts into Plasma RTOS.

Exports:
  1. From /home/utkarsh/manuscript (`python3 -m manuscript gen-headers`):
     - arch/ms32/include/ms32_csr.h
     - arch/ms32/include/ms32_abi.h
     - arch/ms32/include/ms32_intrinsics.h
     - arch/ms32/include/nucleus_tang_primer_25k.ld
  2. From /home/utkarsh/nucleus (`sw/bsp/nucleus_mmap.h`, `sw/drivers/nucleus_hal.h`):
     - arch/ms32/include/nucleus_mmap.h
     - arch/ms32/include/nucleus_hal.h
  3. Generated directly from `spec/ms32_isa.json` + Nucleus MMIO map:
     - arch/ms32/include/ms32_equ.inc  (Pure .equ constants for Manuscript assembler)
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


PLASMA_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_MANUSCRIPT_DIR = Path(os.environ.get("MANUSCRIPT_DIR", "/home/utkarsh/manuscript"))
DEFAULT_NUCLEUS_DIR = Path(os.environ.get("NUCLEUS_DIR", "/home/utkarsh/nucleus"))


def generate_ms32_equ_inc(manuscript_dir: Path) -> str:
    """Generate canonical .equ constants directly from spec/ms32_isa.json."""
    if str(manuscript_dir) not in sys.path:
        sys.path.insert(0, str(manuscript_dir))
    from manuscript.isa import load_isa_spec

    spec = load_isa_spec(manuscript_dir / "spec" / "ms32_isa.json")
    lines = [
        "; =============================================================================",
        f"; Auto-generated MS32 + Nucleus SoC Assembly Constants (ISA v{spec.version})",
        "; Source: /home/utkarsh/manuscript/spec/ms32_isa.json + Nucleus MMIO",
        "; License: Apache-2.0",
        "; DO NOT EDIT MANUALLY - regenerate via: python3 scripts/sync_contracts.py",
        "; =============================================================================",
        "",
        f".equ MS32_ISA_ID_VALUE,         0x{spec.isa_id_value:08X}",
        f".equ MS32_EXT_MASK_BASE,        0x{spec.ext_mask_value():08X}",
        "",
        "; ---- PSW Control Bits ----",
        ".equ PSW_PRIV,                  0x00000001",
        ".equ PSW_IE,                    0x00000002",
        ".equ PSW_FPU_EN,                0x00000004",
        ".equ PSW_MPU_EN,                0x00000008",
        ".equ PSW_AUTO_SP,               0x00000010",
        ".equ PSW_KMPU_EN,               0x00000020",
        ".equ PSW_PRIO_SHIFT,            8",
        ".equ PSW_PRIO_MASK,             0x00000F00",
        "",
        "; ---- MPU Base Attribute Bits ----",
        ".equ MPU_EN,                    0x01",
        ".equ MPU_R,                     0x02",
        ".equ MPU_W,                     0x04",
        ".equ MPU_X,                     0x08",
        ".equ MPU_USER,                  0x10",
        ".equ MPU_CACHE,                 0x20",
        ".equ MPU_LOCK,                  0x40",
        ".equ MPU_KERN_RO,               0x03",
        ".equ MPU_KERN_RW,               0x07",
        ".equ MPU_KERN_RX,               0x0B",
        ".equ MPU_USER_RX,               0x1B",
        ".equ MPU_USER_RW,               0x17",
        ".equ MPU_USER_RWX,              0x1F",
        "",
        "; ---- Synchronous Exception Codes (ECAUSE[15:0]) ----",
    ]
    for code, exc in sorted(spec.exceptions_by_code.items()):
        lines.append(f".equ MS32_{exc['name']:<22s}, {code}")

    lines.extend([
        "",
        "; ---- CLIC Interrupt IDs (IRQ0..IRQ31) ----",
    ])
    for irq_id, irq in sorted(spec.interrupts_by_id.items()):
        lines.append(f".equ MS32_{irq['name']:<22s}, {irq_id}")
    lines.extend([
        ".equ NUCLEUS_IRQ_WDT          , 8",
        ".equ NUCLEUS_IRQ_TIMER_PWM    , 9",
        "",
        "; ---- MS32-EABI 144-Byte Preemption Context Frame Offsets ----",
        ".equ CTX_EPC,                   0",
        ".equ CTX_EPSW,                  4",
        ".equ CTX_RA,                    8",
        ".equ CTX_USP,                   12",
        ".equ CTX_GP,                    16",
        ".equ CTX_TP,                    20",
        ".equ CTX_T0,                    24",
        ".equ CTX_T1,                    28",
        ".equ CTX_T2,                    32",
        ".equ CTX_FP,                    36",
        ".equ CTX_S1,                    40",
        ".equ CTX_A0,                    44",
        ".equ CTX_A1,                    48",
        ".equ CTX_A2,                    52",
        ".equ CTX_A3,                    56",
        ".equ CTX_A4,                    60",
        ".equ CTX_A5,                    64",
        ".equ CTX_S2,                    68",
        ".equ CTX_S3,                    72",
        ".equ CTX_S4,                    76",
        ".equ CTX_S5,                    80",
        ".equ CTX_S6,                    84",
        ".equ CTX_S7,                    88",
        ".equ CTX_S8,                    92",
        ".equ CTX_S9,                    96",
        ".equ CTX_T3,                    100",
        ".equ CTX_T4,                    104",
        ".equ CTX_T5,                    108",
        ".equ CTX_T6,                    112",
        ".equ CTX_T7,                    116",
        ".equ CTX_T8,                    120",
        ".equ CTX_S10,                   124",
        ".equ CTX_T9,                    128",
        ".equ CTX_ACC_LO,                132",
        ".equ CTX_ACC_HI,                136",
        ".equ CTX_PAD,                   140",
        ".equ CTX_FRAME_SIZE,            144",
        "",
        "; ---- Architectural Memory Windows ----",
    ])
    for region, info in spec.memory_map.items():
        lines.append(f".equ MS32_{region}_BASE, 0x{int(info['base'], 0):08X}")
        lines.append(f".equ MS32_{region}_SIZE, 0x{int(info['size'], 0):08X}")

    lines.extend([
        "",
        "; ---- Nucleus Single-Chip SoC MMIO Registers ----",
        ".equ MMIO_UART0_TX,             0xF0000000",
        ".equ MMIO_UART0_RX,             0xF0000004",
        ".equ MMIO_UART0_STATUS,         0xF0000008",
        ".equ MMIO_UART0_BAUD_DIV,       0xF000000C",
        ".equ MMIO_UART0_IRQ_CTRL,       0xF0000010",
        ".equ MMIO_UART0_FIFO_LEVEL,     0xF0000014",
        ".equ MMIO_SIM_EXIT,             0xF0000FFC",
        ".equ MMIO_GPIO_IN,              0xF0001000",
        ".equ MMIO_GPIO_OUT,             0xF0001004",
        ".equ MMIO_GPIO_DIR,             0xF0001008",
        ".equ MMIO_GPIO_IRQ_RISE,        0xF000100C",
        ".equ MMIO_GPIO_IRQ_PEND,        0xF0001010",
        ".equ MMIO_SPI0_CTRL,            0xF0002000",
        ".equ MMIO_SPI0_STATUS,          0xF0002004",
        ".equ MMIO_SPI0_TX,              0xF0002008",
        ".equ MMIO_SPI0_RX,              0xF000200C",
        ".equ MMIO_SPI0_CLK_DIV,         0xF0002010",
        ".equ MMIO_SPI0_CS_MASK,         0xF0002014",
        ".equ MMIO_I2C0_CTRL,            0xF0003000",
        ".equ MMIO_I2C0_STATUS,          0xF0003004",
        ".equ MMIO_I2C0_DATA,            0xF0003008",
        ".equ MMIO_I2C0_CLK_DIV,         0xF000300C",
        ".equ MMIO_DMA0_SRC,             0xF0004000",
        ".equ MMIO_DMA0_DST,             0xF0004004",
        ".equ MMIO_DMA0_LEN,             0xF0004008",
        ".equ MMIO_DMA0_CTRL,            0xF000400C",
        ".equ MMIO_DMA0_STATUS,          0xF0004010",
        ".equ MMIO_WDT_LOAD,            0xF0005000",
        ".equ MMIO_WDT_COUNT,           0xF0005004",
        ".equ MMIO_WDT_CTRL,            0xF0005008",
        ".equ MMIO_WDT_KEY,             0xF000500C",
        ".equ MMIO_WDT_STATUS,          0xF0005010",
        ".equ MMIO_WDT_WINDOW,          0xF0005014",
        ".equ MMIO_TIM_CTRL,            0xF0006000",
        ".equ MMIO_TIM_PSC,             0xF0006004",
        ".equ MMIO_TIM_CNT,             0xF0006008",
        ".equ MMIO_TIM_ARR,             0xF000600C",
        ".equ MMIO_TIM_SR,              0xF0006010",
        ".equ MMIO_TIM_CCR0,            0xF0006014",
        ".equ MMIO_CRC_STATE,           0xF0007000",
        ".equ MMIO_CRC_DATA32,          0xF0007004",
        ".equ MMIO_CRC_DATA8,           0xF0007008",
        ".equ MMIO_CRC_RESULT,          0xF000700C",
        ".equ MMIO_RNG_CTRL,            0xF0007010",
        ".equ MMIO_RNG_DATA,            0xF0007014",
        ".equ MMIO_HIL_TX,              0xF0008000",
        ".equ MMIO_HIL_RX,              0xF0008004",
        ".equ MMIO_HIL_STATUS,          0xF0008008",
        ".equ MMIO_HIL_CTRL,            0xF000800C",
        ".equ MMIO_HIL_SEQ,             0xF0008010",
        ".equ MMIO_HIL_RX_PKT_CNT,      0xF0008014",
        ".equ MMIO_HIL_ERR_CNT,         0xF0008018",
        ".equ MMIO_SYSCTRL_BOARD_ID,    0xF000F000",
        ".equ MMIO_SYSCTRL_CLK_HZ,      0xF000F004",
        ".equ MMIO_SYSCTRL_RESET_CAUSE, 0xF000F008",
        ".equ MMIO_SYSCTRL_SOFT_RESET,  0xF000F00C",
        ".equ MMIO_SYSCTRL_CAPABILITY,  0xF000F010",
        ".equ MMIO_SYSCTRL_UPTIME_US,   0xF000F014",
        ".equ MMIO_SYSCTRL_SCRATCH,     0xF000F018",
        "",
    ])
    return "\n".join(lines)


def sync_all(manuscript_dir: Path, nucleus_dir: Path) -> None:
    if not (manuscript_dir / "spec" / "ms32_isa.json").is_file():
        raise FileNotFoundError(f"Manuscript ISA repository not found at {manuscript_dir}")
    if not (nucleus_dir / "sw" / "bsp" / "nucleus_mmap.h").is_file():
        raise FileNotFoundError(f"Nucleus CPU SoC repository not found at {nucleus_dir}")

    inc_dir = PLASMA_ROOT / "arch" / "ms32" / "include"
    inc_dir.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory() as tmp:
        tmp_dir = Path(tmp)
        env = dict(os.environ)
        env["PYTHONPATH"] = str(manuscript_dir)
        subprocess.run(
            [sys.executable, "-m", "manuscript", "gen-headers", "--out", str(tmp_dir)],
            check=True,
            env=env,
        )
        for fname in ("ms32_csr.h", "ms32_abi.h", "ms32_intrinsics.h", "nucleus_tang_primer_25k.ld"):
            shutil.copy2(tmp_dir / fname, inc_dir / fname)

    shutil.copy2(nucleus_dir / "sw" / "bsp" / "nucleus_mmap.h", inc_dir / "nucleus_mmap.h")
    shutil.copy2(nucleus_dir / "sw" / "drivers" / "nucleus_hal.h", inc_dir / "nucleus_hal.h")

    equ_text = generate_ms32_equ_inc(manuscript_dir)
    (inc_dir / "ms32_equ.inc").write_text(equ_text, encoding="utf-8")

    print(f"Synced Manuscript & Nucleus contracts -> {inc_dir}")


def main() -> int:
    parser = argparse.ArgumentParser(description="Synchronize Manuscript ISA & Nucleus SoC contracts into Plasma RTOS")
    parser.add_argument("--manuscript-dir", type=Path, default=DEFAULT_MANUSCRIPT_DIR)
    parser.add_argument("--nucleus-dir", type=Path, default=DEFAULT_NUCLEUS_DIR)
    args = parser.parse_args()
    sync_all(args.manuscript_dir, args.nucleus_dir)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
