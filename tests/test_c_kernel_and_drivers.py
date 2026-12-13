"""Compile & run C99 target syntax check + native ASan/UBSan kernel/MPU/sync/driver suite."""

from __future__ import annotations

import shutil
import subprocess
from pathlib import Path
import pytest


PLASMA_ROOT = Path(__file__).resolve().parent.parent

C_COMMON = [
    "kernel/src/plasma_sched.c",
    "kernel/src/plasma_task.c",
    "kernel/src/plasma_mpu.c",
    "kernel/src/plasma_sync.c",
    "kernel/src/plasma_mem.c",
    "kernel/src/plasma_hil_ipc.c",
    "kernel/src/plasma_timer.c",
    "kernel/src/plasma_event.c",
    "kernel/src/plasma_health.c",
    "kernel/src/plasma_diag.c",
    "drivers/plasma_uart_drv.c",
    "drivers/plasma_timer_wdt_drv.c",
    "drivers/plasma_hil_drv.c",
    "drivers/plasma_periph_drv.c",
    "drivers/plasma_flash_kv.c",
    "drivers/plasma_bus_drv.c",
    "services/shell/plasma_shell.c",
]


def test_ms32_c99_target_syntax_clean() -> None:
    cc = shutil.which("gcc") or shutil.which("clang")
    if cc is None:
        pytest.skip("Neither gcc nor clang found in PATH")

    subprocess.run(
        [
            cc,
            "-std=c99",
            "-Wall",
            "-Wextra",
            "-Werror",
            f"-I{PLASMA_ROOT / 'include'}",
            f"-I{PLASMA_ROOT / 'arch' / 'ms32' / 'include'}",
            "-fsyntax-only",
            str(PLASMA_ROOT / "arch" / "ms32" / "arch_context.c"),
            *[str(PLASMA_ROOT / p) for p in C_COMMON],
        ],
        check=True,
    )


def test_c99_host_kernel_and_drivers_suite_with_sanitizers(tmp_path: Path) -> None:
    cc = shutil.which("gcc") or shutil.which("clang")
    if cc is None:
        pytest.skip("Neither gcc nor clang found in PATH")

    exe = tmp_path / "test_plasma_c_suite"
    subprocess.run(
        [
            cc,
            "-std=c99",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-pedantic",
            "-O1",
            "-g",
            "-fsanitize=address,undefined",
            "-DPLASMA_HOST_SIM",
            f"-I{PLASMA_ROOT / 'include'}",
            f"-I{PLASMA_ROOT / 'arch' / 'host_sim'}",
            f"-I{PLASMA_ROOT / 'arch' / 'ms32' / 'include'}",
            str(PLASMA_ROOT / "arch" / "host_sim" / "plasma_host_hal.c"),
            *[str(PLASMA_ROOT / p) for p in C_COMMON],
            str(PLASMA_ROOT / "tests" / "c_harness" / "test_plasma_c_suite.c"),
            "-o",
            str(exe),
        ],
        check=True,
    )

    res = subprocess.run([str(exe)], capture_output=True, text=True, check=True)
    assert "[C99-SUITE] All 10 Plasma RTOS C99 kernel, MPU, sync, pool, timer, event, health, flash/KV, bus & shell tests PASSED!" in res.stdout
