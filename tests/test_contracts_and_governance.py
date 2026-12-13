"""Verify governance, licensing, ABI/TCB parity, and Manuscript/Nucleus contract sync."""

from __future__ import annotations

import os
import re
import subprocess
import sys
from pathlib import Path
import pytest


PLASMA_ROOT = Path(__file__).resolve().parent.parent
MANUSCRIPT_DIR = Path(os.environ.get("MANUSCRIPT_DIR", "/home/utkarsh/manuscript"))
NUCLEUS_DIR = Path(os.environ.get("NUCLEUS_DIR", "/home/utkarsh/nucleus"))


def test_license_notice_gitignore_and_docs_complete() -> None:
    lic = (PLASMA_ROOT / "LICENSE").read_text(encoding="utf-8")
    assert "Apache License" in lic and "Version 2.0" in lic

    notice = (PLASMA_ROOT / "NOTICE").read_text(encoding="utf-8")
    assert "Manuscript-32" in notice and "Nucleus" in notice and "Plasma" in notice

    gitignore = (PLASMA_ROOT / ".gitignore").read_text(encoding="utf-8")
    for pat in ("build/", "*.o", "*.elf", "*.bin", "*.hex", "*.mi", "*.ms32x", "impl/", "obj_dir/", "*.fs", "*.vcd", "__pycache__/"):
        assert pat in gitignore, f".gitignore missing '{pat}'"

    readme = (PLASMA_ROOT / "README.md").read_text(encoding="utf-8")
    assert "Apache-2.0" in readme and "SHL-2.1" in readme
    assert "Tang Primer 25K" in readme and "Manuscript" in readme and "Nucleus" in readme

    progress = (PLASMA_ROOT / "PROGRESS.md").read_text(encoding="utf-8")
    assert "Completed" in progress and "Remaining" in progress

    for rel in (
        "docs/ARCHITECTURE_AND_ECOSYSTEM.md",
        "docs/KERNEL_AND_MPU_DESIGN.md",
        "docs/DRIVER_AND_MIDDLEWARE_MANUAL.md",
        "docs/PORTING_AND_FPGA_HIL_GUIDE.md",
        "docs/VERIFICATION_PLAN.md",
        "include/plasma_timer.h",
        "include/plasma_event.h",
        "include/plasma_health.h",
        "include/plasma_diag.h",
        "include/plasma_flash_kv.h",
        "include/plasma_bus_drv.h",
        "include/plasma_shell.h",
        "boards/tang_primer_25k/board_config.h",
        "boards/generic_fpga/board_config.h",
        ".github/workflows/ci.yml",
        "Makefile",
    ):
        assert (PLASMA_ROOT / rel).is_file(), f"Missing deliverable: {rel}"


def test_abi_and_tcb_offsets_match_across_c_and_assembly() -> None:
    abi_h = (PLASMA_ROOT / "arch" / "ms32" / "include" / "ms32_abi.h").read_text(encoding="utf-8")
    equ_inc = (PLASMA_ROOT / "arch" / "ms32" / "include" / "ms32_equ.inc").read_text(encoding="utf-8")
    trap_s = (PLASMA_ROOT / "arch" / "ms32" / "trap_entry.s").read_text(encoding="utf-8")
    sched_s = (PLASMA_ROOT / "kernel" / "asm" / "plasma_sched.s").read_text(encoding="utf-8")
    syscall_s = (PLASMA_ROOT / "kernel" / "asm" / "plasma_syscall.s").read_text(encoding="utf-8")
    cfg_h = (PLASMA_ROOT / "include" / "plasma_config.h").read_text(encoding="utf-8")
    kern_h = (PLASMA_ROOT / "include" / "plasma_kernel.h").read_text(encoding="utf-8")

    # 144-byte context frame parity
    assert "MS32_CTX_FRAME_SIZE (36 * 4)" in abi_h
    assert re.search(r"\.equ\s+CTX_FRAME_SIZE,\s+144\b", equ_inc)
    assert re.search(r"\.equ\s+CTX_FRAME_SIZE,\s+144\b", trap_s)
    assert re.search(r"\.equ\s+CTX_FRAME_SIZE,\s+144\b", sched_s)

    # 64-byte TCB & 16-task capacity parity across C headers and native MS32 assembly
    assert re.search(r"#define\s+PLASMA_MAX_TASKS\s+16u\b", cfg_h)
    assert "sizeof(plasma_tcb_t) == 64u" in kern_h
    assert re.search(r"\.equ\s+MAX_TASKS,\s+16\b", sched_s)
    assert ".space 16 * 136" in trap_s
    assert re.search(r"\.equ\s+TCB_SIZE,\s+64\b", sched_s)
    assert re.search(r"\.equ\s+TCB_KSTACK_SP,\s+0\b", sched_s)
    assert re.search(r"\.equ\s+TCB_MPU_BASE3,\s+24\b", sched_s)
    assert re.search(r"\.equ\s+TCB_TASK_ID,\s+56\b", sched_s)
    for sys_lbl in ("sys_get_stats", "sys_stack_used", "sys_blackbox_info", "sys_get_cycles"):
        assert f"{sys_lbl}:" in syscall_s


def test_contract_headers_in_sync_with_manuscript_and_nucleus() -> None:
    if not (MANUSCRIPT_DIR / "spec" / "ms32_isa.json").is_file():
        if os.environ.get("PLASMA_STANDALONE") == "1":
            pytest.skip("PLASMA_STANDALONE=1 set and Manuscript checkout not present")
        raise FileNotFoundError(f"Manuscript ISA not found at {MANUSCRIPT_DIR}")
    if not (NUCLEUS_DIR / "sw" / "bsp" / "nucleus_mmap.h").is_file():
        if os.environ.get("PLASMA_STANDALONE") == "1":
            pytest.skip("PLASMA_STANDALONE=1 set and Nucleus checkout not present")
        raise FileNotFoundError(f"Nucleus SoC not found at {NUCLEUS_DIR}")

    if str(MANUSCRIPT_DIR) not in sys.path:
        sys.path.insert(0, str(MANUSCRIPT_DIR))
    if str(PLASMA_ROOT / "scripts") not in sys.path:
        sys.path.insert(0, str(PLASMA_ROOT / "scripts"))

    from manuscript.isa import load_isa_spec
    from manuscript.codegen import (
        generate_c_headers,
        generate_intrinsics_header,
        generate_linker_script,
    )
    from sync_contracts import generate_ms32_equ_inc

    spec = load_isa_spec(MANUSCRIPT_DIR / "spec" / "ms32_isa.json")
    exp_csr, exp_abi = generate_c_headers(spec)
    exp_intr = generate_intrinsics_header(spec)
    exp_ld = generate_linker_script(spec)
    exp_equ = generate_ms32_equ_inc(MANUSCRIPT_DIR)

    inc = PLASMA_ROOT / "arch" / "ms32" / "include"
    assert (inc / "ms32_csr.h").read_text(encoding="utf-8") == exp_csr
    assert (inc / "ms32_abi.h").read_text(encoding="utf-8") == exp_abi
    assert (inc / "ms32_intrinsics.h").read_text(encoding="utf-8") == exp_intr
    assert (inc / "nucleus_tang_primer_25k.ld").read_text(encoding="utf-8") == exp_ld
    assert (inc / "ms32_equ.inc").read_text(encoding="utf-8") == exp_equ

    assert (inc / "nucleus_mmap.h").read_text(encoding="utf-8") == (NUCLEUS_DIR / "sw" / "bsp" / "nucleus_mmap.h").read_text(encoding="utf-8")
    assert (inc / "nucleus_hal.h").read_text(encoding="utf-8") == (NUCLEUS_DIR / "sw" / "drivers" / "nucleus_hal.h").read_text(encoding="utf-8")


def test_push_to_github_dry_run_clean() -> None:
    res = subprocess.run(
        [sys.executable, str(PLASMA_ROOT / "push_to_github.py"), "--skip-tests", "--dry-run"],
        cwd=PLASMA_ROOT,
        capture_output=True,
        text=True,
        check=True,
    )
    assert "Dry run complete" in res.stdout
    assert not re.search(r"add 'build/", res.stdout)
