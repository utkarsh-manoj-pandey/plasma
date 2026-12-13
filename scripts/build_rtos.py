#!/usr/bin/env python3
"""Build multi-module Plasma RTOS images (.elf, .ms32x, .bin, .hex, .mi, .map) using Manuscript ms32-ld."""

from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path


PLASMA_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_MANUSCRIPT_DIR = Path(os.environ.get("MANUSCRIPT_DIR", "/home/utkarsh/manuscript"))

KERNEL_MODULES = [
    "arch/ms32/boot/crt0.s",
    "arch/ms32/trap_entry.s",
    "kernel/asm/plasma_sched.s",
    "kernel/asm/plasma_mpu.s",
    "kernel/asm/plasma_sync.s",
    "kernel/asm/plasma_syscall.s",
    "kernel/asm/plasma_drivers.s",
]

APP_ENTRIES = {
    "plasma_rtos_demo": "apps/plasma_rtos_demo/app_main.s",
    "plasma_dual_hil": "apps/plasma_dual_hil/app_dual_hil.s",
    "plasma_fpu_lazy": "apps/plasma_fpu_lazy/app_fpu_lazy.s",
    "plasma_industrial_suite": "apps/plasma_industrial_suite/app_industrial.s",
}


def build_app(
    app_name: str,
    *,
    manuscript_dir: Path = DEFAULT_MANUSCRIPT_DIR,
    out_dir: Path | None = None,
    base_addr: int = 0x10000000,
    ram_base: int | None = None,
    stack_top: int = 0x10018000,
) -> Path:
    if app_name not in APP_ENTRIES:
        raise ValueError(f"Unknown Plasma app '{app_name}'; expected one of {sorted(APP_ENTRIES)}")
    if str(manuscript_dir) not in sys.path:
        sys.path.insert(0, str(manuscript_dir))

    from manuscript.linker import Linker, LinkerConfig

    files = [PLASMA_ROOT / rel for rel in (*KERNEL_MODULES, APP_ENTRIES[app_name])]
    linker = Linker()
    cfg = LinkerConfig(
        base_addr=base_addr,
        ram_base=ram_base,
        stack_top=stack_top,
        entry_symbol="_start",
    )
    res = linker.link_files(files, config=cfg)

    target_dir = out_dir or (PLASMA_ROOT / "build" / app_name)
    target_dir.mkdir(parents=True, exist_ok=True)
    stem = target_dir / app_name

    Path(f"{stem}.bin").write_bytes(res.image.flat_bytes())
    Path(f"{stem}.hex").write_text(res.image.to_verilog_hex(word_addressed=False), encoding="utf-8")
    Path(f"{stem}.word.hex").write_text(res.image.to_verilog_hex(word_addressed=True), encoding="utf-8")
    Path(f"{stem}.mem").write_text(res.image.to_byte_mem(), encoding="utf-8")
    Path(f"{stem}.mi").write_text(res.image.to_gowin_mi(), encoding="utf-8")
    Path(f"{stem}.ms32x").write_bytes(res.image.to_ms32x())
    Path(f"{stem}.elf").write_bytes(res.image.to_elf32())
    Path(f"{stem}.lst").write_text("\n".join(res.image.listing) + "\n", encoding="utf-8")
    Path(f"{stem}.map").write_text(res.linker_map, encoding="utf-8")

    print(
        f"[build] {app_name}: base=0x{base_addr:08X} entry=0x{res.image.entry_addr:08X} "
        f"bytes={len(res.image.flat_bytes())} ({res.bsram_18k_blocks}/56 GW5A B-SRAMs) -> {target_dir}"
    )
    return Path(f"{stem}.elf")


def main() -> int:
    parser = argparse.ArgumentParser(description="Build Plasma RTOS multi-module MS32 images")
    parser.add_argument("--app", choices=["all", *APP_ENTRIES.keys()], default="all")
    parser.add_argument("--manuscript-dir", type=Path, default=DEFAULT_MANUSCRIPT_DIR)
    parser.add_argument("--base", type=lambda x: int(x, 0), default=0x10000000)
    parser.add_argument("--ram-base", type=lambda x: int(x, 0), default=None)
    parser.add_argument("--stack-top", type=lambda x: int(x, 0), default=0x10018000)
    args = parser.parse_args()

    apps = list(APP_ENTRIES.keys()) if args.app == "all" else [args.app]
    for name in apps:
        build_app(
            name,
            manuscript_dir=args.manuscript_dir,
            base_addr=args.base,
            ram_base=args.ram_base,
            stack_top=args.stack_top,
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
