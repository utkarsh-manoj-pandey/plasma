"""End-to-end execution of Plasma RTOS multi-module MS32 images on ManuscriptSimulator & Nucleus Boot ROM."""

from __future__ import annotations

import os
import sys
from pathlib import Path
import pytest


PLASMA_ROOT = Path(__file__).resolve().parent.parent
MANUSCRIPT_DIR = Path(os.environ.get("MANUSCRIPT_DIR", "/home/utkarsh/manuscript"))
NUCLEUS_DIR = Path(os.environ.get("NUCLEUS_DIR", "/home/utkarsh/nucleus"))

if str(PLASMA_ROOT / "scripts") not in sys.path:
    sys.path.insert(0, str(PLASMA_ROOT / "scripts"))


def _require_manuscript():
    if not (MANUSCRIPT_DIR / "spec" / "ms32_isa.json").is_file():
        if os.environ.get("PLASMA_STANDALONE") == "1":
            pytest.skip("PLASMA_STANDALONE=1 set and Manuscript checkout not present")
        raise FileNotFoundError(f"Manuscript ISA repository not found at {MANUSCRIPT_DIR}")
    if str(MANUSCRIPT_DIR) not in sys.path:
        sys.path.insert(0, str(MANUSCRIPT_DIR))
    from manuscript.assembler import Assembler
    from manuscript.linker import Linker, LinkerConfig
    from manuscript.simulator import ManuscriptSimulator
    return Assembler, Linker, LinkerConfig, ManuscriptSimulator


def _link_app(app_rel: str, *, base_addr: int = 0x10000000, ram_base: int | None = None):
    _Assembler, Linker, LinkerConfig, _Sim = _require_manuscript()
    from build_rtos import KERNEL_MODULES

    files = [PLASMA_ROOT / rel for rel in (*KERNEL_MODULES, app_rel)]
    cfg = LinkerConfig(
        base_addr=base_addr,
        ram_base=ram_base,
        stack_top=0x10018000,
        entry_symbol="_start",
    )
    return Linker().link_files(files, config=cfg)


def test_plasma_rtos_multitask_mpu_dsp_wfi_direct_rom_ram() -> None:
    """Link Plasma RTOS across ROM (0x0) + RAM (0x10000000) and execute end-to-end."""
    _Assembler, _Linker, _LinkerConfig, ManuscriptSimulator = _require_manuscript()
    res = _link_app("apps/plasma_rtos_demo/app_main.s", base_addr=0x00000000, ram_base=0x10000000)

    sim = ManuscriptSimulator(enable_fpu=False)
    sim.load_image(res.image)
    out = sim.run(max_steps=100_000)

    assert out.halted and out.exit_code == 0, f"stop={out.stop_reason} uart={out.uart_output!r}"
    assert "[PLASMA] v0.1 Booting" in out.uart_output
    assert "[TASK-1] Probing Kernel RAM" in out.uart_output
    assert "[PLASMA-MPU] Fault isolated! Task=0x00000001" in out.uart_output
    assert "[TASK-2] Zfx ACC64 preemption-safe + DOT16 + AMOADD PASS" in out.uart_output
    assert "[PLASMA] Multi-task MPU + CLZ + WFI + CRC32 + DSP PASS" in out.uart_output


def test_nucleus_bootrom_boots_plasma_rtos_from_xip_flash_to_itcm() -> None:
    """Boot Nucleus Stage-0 CRC-32 Boot ROM @ 0x0 -> validate & relocate Plasma RTOS MS32X @ 0x30200000 -> ITCM."""
    Assembler, _Linker, _LinkerConfig, ManuscriptSimulator = _require_manuscript()
    bootrom_path = NUCLEUS_DIR / "sw" / "bootrom" / "boot_rom_stage0.s"
    if not bootrom_path.is_file():
        if os.environ.get("PLASMA_STANDALONE") == "1":
            pytest.skip("Nucleus Boot ROM not present in standalone mode")
        raise FileNotFoundError(f"Nucleus Boot ROM missing at {bootrom_path}")

    rom_img = Assembler(base_addr=0x00000000).assemble(bootrom_path.read_text(encoding="utf-8"))
    plasma_res = _link_app("apps/plasma_rtos_demo/app_main.s", base_addr=0x10000000)
    ms32x_bytes = plasma_res.image.to_ms32x()
    assert len(plasma_res.image.flat_bytes()) <= 64 * 1024  # Fits even on 64 KB generic FPGA TCM floor!

    sim = ManuscriptSimulator(enable_fpu=False)
    sim.load_image(rom_img)
    sim.memory.write_bytes(0x30200000, ms32x_bytes)

    out = sim.run(max_steps=2_500_000)
    assert out.halted and out.exit_code == 0, f"stop={out.stop_reason} uart={out.uart_output!r}"
    assert "[NUCLEUS] Verified MS32X image -> Jumping to ITCM" in out.uart_output
    assert "[PLASMA-MPU] Fault isolated! Task=0x00000001" in out.uart_output
    assert "[PLASMA] Multi-task MPU + CLZ + WFI + CRC32 + DSP PASS" in out.uart_output


def test_plasma_dual_board_tang_primer_25k_hil_ipc() -> None:
    """Simulate two linked Tang Primer 25K boards running identical Plasma RTOS ELF over HIL_LINK IRQ7."""
    _Assembler, _Linker, _LinkerConfig, ManuscriptSimulator = _require_manuscript()
    res = _link_app("apps/plasma_dual_hil/app_dual_hil.s", base_addr=0x10000000)
    elf_bytes = res.image.to_elf32()

    sim_b0 = ManuscriptSimulator(enable_fpu=False, board_id=0)
    sim_b1 = ManuscriptSimulator(enable_fpu=False, board_id=1)
    sim_b0.connect_hil_peer(sim_b1)
    sim_b0.load_elf(elf_bytes)
    sim_b1.load_elf(elf_bytes)

    # Interleave lock-step dual-board cycles over PMOD HIL_LINK
    for _ in range(100_000):
        if not sim_b0.halted:
            sim_b0.step()
        if not sim_b1.halted:
            sim_b1.step()
        if sim_b0.halted and sim_b1.halted:
            break

    assert sim_b0.halted and sim_b0.exit_code == 0, f"B0 failed: {sim_b0.uart_tx!r}"
    assert sim_b1.halted and sim_b1.exit_code == 0, f"B1 failed: {sim_b1.uart_tx!r}"
    assert "Board #0 User MPU Task received CRC32-verified PONG via IRQ7 -> PASS" in sim_b0.uart_tx.decode("latin-1")
    assert "Board #1 User MPU Task replied CRC32-verified PONG via IRQ7 -> PASS" in sim_b1.uart_tx.decode("latin-1")


def test_plasma_lazy_fpu_context_switching() -> None:
    """Verify Lazy PSW.FPU_EN context switching across two User tasks on MS32IMABF_Zfx."""
    _Assembler, _Linker, _LinkerConfig, ManuscriptSimulator = _require_manuscript()
    res = _link_app("apps/plasma_fpu_lazy/app_fpu_lazy.s", base_addr=0x10000000)

    sim = ManuscriptSimulator(enable_fpu=True)
    sim.load_elf(res.image.to_elf32())
    out = sim.run(max_steps=100_000)

    assert out.halted and out.exit_code == 0, f"stop={out.stop_reason} uart={out.uart_output!r}"
    assert "[PLASMA-FPU] Lazy PSW.FPU_EN context switch verified -> PASS" in out.uart_output


def test_plasma_stack_guard_overflow_and_lr_sc_mutex_ring() -> None:
    """Verify 256B User stack overflow guard page traps MPU fault & LR.W/SC.W mutex + ring queue work on ISS."""
    _Assembler, Linker, LinkerConfig, ManuscriptSimulator = _require_manuscript()
    from build_rtos import KERNEL_MODULES

    custom_app = """
    .equ SYS_EXIT,       0
    .equ SYS_UART_PUTS,  3
    .equ SYS_MPU_FAULTS, 8

    .data
    .balign 256
    g_pad_page:    .space 256, 0
    .balign 256
    g_shared_sync:
        .space 8, 0     ; mutex (8B)
        .space 80, 0    ; ring queue (80B)
        .space 168, 0

    .text
    .global plasma_kernel_main

    plasma_kernel_main:
        addi    sp, sp, -16
        sw      ra, 12(sp)
        call    plasma_mpu_init_static
        la      a0, g_shared_sync
        addi    a1, a0, 256
        call    plasma_mpu_set_ipc_window
        li      a0, 2500
        call    plasma_sched_init

        la      a0, task_stack_overflow
        li      a1, 0
        li      a2, 12
        li      a3, 0
        call    plasma_task_create

        la      a0, task_sync_verifier
        li      a1, 0
        li      a2, 8
        li      a3, 2
        call    plasma_task_create

        call    plasma_sched_start

    task_stack_overflow:
        ; Write 32 bytes below active 256B user stack -> lands in 256B guard page (Region 6)!
        addi    t0, sp, -320
        sw      zero, 0(t0)
        li      a0, 97
        syscall SYS_EXIT

    task_sync_verifier:
        syscall SYS_MPU_FAULTS
        li      t0, 1
        bne     a0, t0, fail

        ; Exercise LR.W/SC.W mutex + thread-safe ring queue in shared Region 5
        la      s0, g_shared_sync
        mv      a0, s0
        li      a1, 2
        call    plasma_mutex_trylock
        li      t0, 1
        bne     a0, t0, fail

        mv      a0, s0
        li      a1, 2
        call    plasma_mutex_trylock
        bnez    a0, fail                  ; Must return 0 when already locked!

        mv      a0, s0
        li      a1, 2
        call    plasma_mutex_unlock
        li      t0, 1
        bne     a0, t0, fail

        addi    s1, s0, 8                 ; ring queue
        mv      a0, s1
        li      a1, 0x13572468
        call    plasma_ring_push
        li      t0, 1
        bne     a0, t0, fail

        addi    sp, sp, -16
        mv      a0, s1
        mv      a1, sp
        call    plasma_ring_pop
        li      t0, 1
        bne     a0, t0, fail
        lw      t1, 0(sp)
        addi    sp, sp, 16
        li      t2, 0x13572468
        bne     t1, t2, fail

        la      a0, msg_guard_ok
        syscall SYS_UART_PUTS
        li      a0, 0
        syscall SYS_EXIT

    fail:
        li      a0, 98
        syscall SYS_EXIT

    .rodata
    msg_guard_ok: .asciz "[PLASMA-GUARD] 256B Stack Guard + LR/SC Mutex + RingQueue PASS\\n"
    """

    units = [(Path(m).name, (PLASMA_ROOT / m).read_text(encoding="utf-8")) for m in KERNEL_MODULES]
    units.append(("custom_guard_app.s", custom_app))
    res = Linker().link_sources(units, config=LinkerConfig(base_addr=0x10000000, stack_top=0x10018000))

    sim = ManuscriptSimulator(enable_fpu=False)
    sim.load_elf(res.image.to_elf32())
    out = sim.run(max_steps=100_000)

    assert out.halted and out.exit_code == 0, f"stop={out.stop_reason} uart={out.uart_output!r}"
    assert "[PLASMA-MPU] Fault isolated! Task=0x00000001" in out.uart_output
    assert "[PLASMA-GUARD] 256B Stack Guard + LR/SC Mutex + RingQueue PASS" in out.uart_output


def test_plasma_industrial_suite_direct_and_bootrom() -> None:
    """Verify v0.2 Industrial Suite (Self-Healing + Guard + IPC + Telemetry + BlackBox) via ELF and Boot ROM."""
    Assembler, _Linker, _LinkerConfig, ManuscriptSimulator = _require_manuscript()
    res = _link_app("apps/plasma_industrial_suite/app_industrial.s", base_addr=0x10000000)

    # 1. Direct ELF32 execution on ManuscriptSimulator
    sim = ManuscriptSimulator(enable_fpu=False)
    sim.load_elf(res.image.to_elf32())
    out = sim.run(max_steps=150_000)
    assert out.halted and out.exit_code == 0, f"stop={out.stop_reason} uart={out.uart_output!r}"
    for marker in (
        "[PLASMA-IND] v0.2 Industrial Qualification Suite Booting",
        "[IND-T1] Auto-restarted safely with a0=1! Self-healing PASS",
        "[PLASMA-MPU] Fault isolated! Task=0x00000002",
        "[IND-T3] DSP ACC64 + DOT16 + LR/SC Mutex + 4x RingPush PASS",
        "[IND-T4] RingPop verified 4x packets + LR/SC Unlock + AMOADD PASS",
        "[IND-T5] Supervisor: MPU=2, SelfHeal=1, CanaryHWM, CRC32, BlackBox PASS",
    ):
        assert marker in out.uart_output, f"Missing marker {marker!r} in:\n{out.uart_output}"

    # 2. Cold boot through Nucleus Stage-0 CRC-32 Boot ROM @ 0x0 -> XIP 0x30200000 -> ITCM
    bootrom_path = NUCLEUS_DIR / "sw" / "bootrom" / "boot_rom_stage0.s"
    if not bootrom_path.is_file():
        if os.environ.get("PLASMA_STANDALONE") == "1":
            return
        raise FileNotFoundError(f"Nucleus Boot ROM missing at {bootrom_path}")

    rom_img = Assembler(base_addr=0x00000000).assemble(bootrom_path.read_text(encoding="utf-8"))
    sim_boot = ManuscriptSimulator(enable_fpu=False)
    sim_boot.load_image(rom_img)
    sim_boot.memory.write_bytes(0x30200000, res.image.to_ms32x())
    out_boot = sim_boot.run(max_steps=2_500_000)
    assert out_boot.halted and out_boot.exit_code == 0, f"stop={out_boot.stop_reason} uart={out_boot.uart_output!r}"
    assert "[NUCLEUS] Verified MS32X image -> Jumping to ITCM" in out_boot.uart_output
    assert "[IND-T5] Supervisor: MPU=2, SelfHeal=1, CanaryHWM, CRC32, BlackBox PASS" in out_boot.uart_output
