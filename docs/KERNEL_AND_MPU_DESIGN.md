# Plasma RTOS — Kernel, Scheduler, Context Frame, Syscall ABI & MPU Design

**ABI:** `MS32-EABI` (`16 B` stack alignment) | **Context Frame:** `144` bytes (`36 × 32-bit` words) | **TCB:** `64` bytes (`PLASMA_MAX_TASKS = 16`) | **Priorities:** `32` (`0` = Idle, `31` = Highest)

---

## 1. Cold Boot, Dynamic Hardware Discovery & CLIC Setup (`arch/ms32/boot/crt0.s`)

1. **Vector Page Isolation (`.vectors`, `256 B` aligned):**
   Places `plasma_vector_table` (`64` 4-byte jump slots: synchronous trap at index `0`, `IRQ0..IRQ31` at indices `16..47`) inside its own aligned `256 B` page so `.text` starts cleanly on the next `256 B` Hardware MPU boundary.
2. **Dynamic TCM & Clock Adaptation (`SYSCTRL` @ `0xF000_F000`):**
   Reads `SYSCTRL.SOC_CAPABILITY` (`+0x10`). When Nucleus signature `"N1"` (`[31:16] == 0x4E31`) is present, computes `tcm_bytes = (cap[5:0]) * 4096` and automatically clamps `__kernel_stack_top` (`0x1000_0000 + tcm_bytes`) so an identical binary boots safely on both `64 KB` generic FPGA builds and `96 KB` Tang Primer 25K builds. Sets `UART0_BAUD_DIV = SYSCTRL.CLK_FREQ_HZ / 115200` dynamically.
3. **Deterministic CLIC Priority Hierarchy:**

| CLIC Line | Source | Priority | Role in Plasma Kernel |
| :---: | :--- | :---: | :--- |
| **`IRQ8`** | Windowed Watchdog Pre-Warning | **`15`** | Highest safety IRQ — preempts normal kernel critical sections (`PRIO_THRESH <= 5`)! |
| **`IRQ7`** | Crossed PMOD `HIL_LINK` | **`8`** | Dual-Board cluster frame ingress into lock-free ring (`g_hil_rx_queue`) |
| **`IRQ6`** | Async `DMA0` | **`7`** | Burst completion notification & callback dispatch |
| **`IRQ3..5`** | `GPIO`, `SPI0`, `I2C0` | **`6`** | Bus master & external pin interrupts |
| **`IRQ2`** | `UART0` Console | **`5`** | Interactive `psh` shell RX FIFO ingress |
| **`IRQ0`** | `TIMECMP` SysTick | **`4`** | Increments 64-bit tick, wakes sleepers, ticks SW timers, requests `IRQ_SW` |
| **`IRQ1`** | `IRQ_SW` (PendSV) | **`1`** | Lowest priority — hardware tail-chains context switch strictly after all HW ISRs unwind |

---

## 2. Zero-Fault `AUTO_SP_SWAP` & Canonical 144-Byte Frame (`arch/ms32/trap_entry.s`)

Whenever an unprivileged User task (`PSW.PRIV == 0`) with `PSW.AUTO_SP == 1` triggers a trap (`SYSCALL`, `MPU_FAULT`, `ILLEGAL_INSTR`) or CLIC interrupt:
1. Hardware **atomically swaps `r2/sp <-> CSR_KSP` / `CSR_USP`** in the WB stage before instruction `0` of the trap vector executes. Even a completely corrupted User stack pointer cannot crash Kernel trap entry.
2. Kernel pushes the exact `144`-byte (`36 × 4`) `MS32-EABI` frame onto `KSP`:

| Frame Offset | Word(s) | Saved Register(s) | Notes |
| :---: | :---: | :--- | :--- |
| `+0x00 .. +0x0C` | `0..3` | `EPC`, `EPSW`, `RA` (`r1`), `USP` (`CSR_USP`) | Restores privilege, return address, and User `sp` cleanly across task switch |
| `+0x10 .. +0x20` | `4..8` | `GP` (`r3`), `TP` (`r4`), `T0..T2` (`r5..r7`) | `TP` holds current `tcb*`; `CTX_KSTACK_SP` is read/written directly at `0(tp)` |
| `+0x24 .. +0x40` | `9..16` | `FP`, `S1`, `A0..A5` (`r8..r15`) | Syscall arguments read/returned via `CTX_A0..A2` |
| `+0x44 .. +0x80` | `17..32` | `S2..S9`, `T3..T9`, `S10` (`r16..r31`) | Full callee- & caller-saved preservation |
| `+0x84 .. +0x8C` | `33..35` | `ACC_LO`, `ACC_HI`, `PAD` | Preserves 64-bit `Zfx` DSP accumulator across every preemption; `144 = 9 × 16` aligned |

---

## 3. Canonical 64-Byte Task Control Block (`plasma_tcb_t` & `plasma_sched.s`)

Verified by `PLASMA_STATIC_ASSERT(sizeof(plasma_tcb_t) == 64u)` and automated pytest offset parity checks:

| Offset | Field (`plasma_kernel.h` / `plasma_sched.s`) | Purpose |
| :---: | :--- | :--- |
| `+0x00` | `kstack_sp` (`TCB_KSTACK_SP`) | Saved `144 B` trap frame top on task's `384 B` private kernel stack |
| `+0x04` | `kstack_top` (`TCB_KSTACK_TOP`) | Initial `KSP` loaded into `CSR_KSP` on context switch |
| `+0x08` | `priority` (`TCB_PRIORITY`) | Active priority `0..31` (temporarily boosted by Priority Inheritance mutexes) |
| `+0x0C` | `state` (`TCB_STATE`) | `0=FREE`, `1=READY`, `2=RUNNING`, `3=SLEEPING`, `4=BLOCKED`, `5=FAULTED`, `6=DEAD` |
| `+0x10..+0x14` | `wake_tick_lo`, `wake_tick_hi` | 64-bit monotonic wakeup deadline |
| `+0x18..+0x1C` | `mpu_base3`, `mpu_limit3` | Dynamic User Stack `Region 3` bounds (`USER R|W`) |
| `+0x20..+0x24` | `mpu_base4`, `mpu_limit4` | Dynamic Private Scratch `Region 4` bounds (`0` if unused) |
| `+0x28..+0x2C` | `entry_addr`, `usp_init` | Entry PC & clean `USP` enabling deterministic self-healing fault restart |
| `+0x30..+0x34` | `fault_count`, `run_ticks` | Per-task hardware MPU isolation counter & CPU execution accounting |
| `+0x38` | `task_id` (`TCB_TASK_ID`) | Slot index `0..15` (also indexes Lazy FPU context slot & Health Supervisor) |
| `+0x3C` | `flags` (`TCB_FLAGS`) | `bit0 = KERNEL`, `bit1 = ALLOW_IPC` (Region 5), `bit2 = RESTART` (self-heal on 1st fault) |

---

## 4. 8-Region Hardware MPU Sandbox & Guard-Page Mechanics (`ms32_mpu.sv`)

Nucleus evaluates all 8 regions concurrently (`addr[31:8]`) with **lowest-index priority (`0` highest, `7` lowest)**:

| Region | Mode / Lock | Attributes | Address Span | Security & Isolation Invariant |
| :---: | :---: | :--- | :--- | :--- |
| **`0`** | Static **`LOCK`** | `EN \| R` | `0x0000_0000 .. 0x0000_00FF` | **Null Pointer & Boot ROM Trap** (No `W`, no `X`, no `USER`) |
| **`1`** | Static **`LOCK`** | `EN \| R \| X \| USER` | `[__text_start .. __rodata_end - 256]` | **Shared Code & Rodata** (Non-writable RX; strictly separated from `.data` via `256 B` pad) |
| **`2`** | Static **`LOCK`** | `EN \| R \| W` | `0xF000_0000 .. 0xFFFF_FF00` | **Kernel-Only SoC MMIO** (Unprivileged hardware access traps to `EXC_MPU_FAULT`) |
| **`3`** | Dynamic / Task | `EN \| R \| W \| USER` | `[ustack_base+256 .. ustack_base+511]` | **Active `256 B` User Stack** — overrides Region `6` (`3 < 6`) |
| **`4`** | Dynamic / Task | `EN \| R \| W \| USER` | Task-private scratchpad (`0` if off) | Overrides Region `6` (`4 < 6`) for private DMA/FFT buffers |
| **`5`** | Dynamic / Task | `EN \| R \| W \| USER` | `[g_ipc_shared_page .. +256]` (`0` if off) | Granted **only** to tasks with `TASK_FLAG_ALLOW_IPC` (`5 < 6`) |
| **`6`** | Static **`LOCK`** | `EN \| R \| W` | `[__data_start .. __bss_end - 256]` | **Kernel Private RAM + All Stack Overflow Guard Pages** (Kernel-only catch-all) |
| **`7`** | Dynamic / Sys | `EN \| R \| W \| USER \| CACHE` | `0x2000_0000+` / `0xE000_0000+` | Optional SDRAM / external Wishbone accelerator grant (`plasma_sdram_grant_user_window`) |

### Why Stack Overflow Traps Immediately in Hardware
Each task's `512 B` slice in `g_ustack_pool` splits cleanly on a `256 B` boundary:
- **Upper `256 B`:** Mapped by `Region 3` (`USER R|W`), painted with canary `0xA55AA55A`.
- **Lower `256 B`:** Excluded from `Region 3`; automatically falls through to **`Region 6` (`KERNEL R|W LOCK`)**.
Any User stack push exceeding `256 B` writes into `Region 6` and triggers `EXC_MPU_FAULT (10)` *before* corrupting any neighboring task's RAM.

### Fault Containment: Self-Healing (`TASK_FLAG_RESTART`) vs Quarantine
On `EXC_MPU_FAULT (10)`:
1. `plasma_mpu_handle_fault()` clears `MPU_CFG` fault flags, logs `[PLASMA-MPU] Fault isolated!`, records `0xB0000000 | (task_id << 8) | 10` in `SYSCTRL.RESET_SCRATCH`, and calls `plasma_sched_fault_handle()`.
2. If `TASK_FLAG_RESTART` is set **and** `fault_count == 1`, the kernel rebuilds a clean `144 B` frame at `tcb->entry_addr` / `tcb->usp_init`, sets `a0 = fault_count` (`1`), and restarts the task safely without halting sibling tasks! A second fault (or a fault without `TASK_FLAG_RESTART`) transitions the task permanently to `STATE_FAULTED`.

---

## 5. Native `SYSCALL` ABI Table (`0 .. 14`, `kernel/asm/plasma_syscall.s`)

Unprivileged tasks request kernel services via `syscall <uimm16>`, passing arguments in `a0..a1` and receiving results in `a0..a2`:

| ID | Symbolic Name | Inputs | Returns | Kernel Service Description |
| :---: | :--- | :--- | :--- | :--- |
| **`0`** | `SYS_EXIT` | `a0 = exit_code` | Does not return | Writes `SIM_EXIT` (`0xF000_0FFC`) & executes `halt` |
| **`1`** | `SYS_YIELD` | — | — | Marks caller `READY` at tail of prio slot & invokes scheduler |
| **`2`** | `SYS_SLEEP` | `a0 = ticks` | — | Blocks task until `g_tick + ticks`; allows tickless `WFI` Idle |
| **`3`** | `SYS_UART_PUTS` | `a0 = char *str` | — | Prints NUL-terminated string over `UART0` |
| **`4`** | `SYS_GET_TICKS` | — | `a0:a1 = 64b ticks` | Atomic 64-bit RTOS tick read |
| **`5`** | `SYS_HIL_SEND` | `a0 = word` | `a0 = 1 (ok) / 0` | Pushes 32-bit word into `HIL_LINK` PMOD TX FIFO |
| **`6`** | `SYS_HIL_RECV` | — | `a0 = word, a1 = valid` | Pops word from `IRQ7`-fed kernel `g_hil_rx_queue` |
| **`7`** | `SYS_TASK_DONE` | — | Does not return | Target of `plasma_task_return_trampoline` -> `STATE_DEAD` |
| **`8`** | `SYS_MPU_FAULTS` | — | `a0 = fault_total` | Returns cumulative isolated MPU fault count |
| **`9`** | `SYS_CRC32` | `a0 = buf, a1 = len` | `a0 = crc32` | Computes IEEE 802.3 CRC-32 (HW Nucleus `CRC_TRNG` or SW fallback) |
| **`10`** | `SYS_BOARD_ID` | — | `a0 = board_id` | Returns latched `SYSCTRL.BOARD_ID[7:0]` (`0` or `1`) |
| **`11`** | `SYS_GET_STATS` | — | `a0 = ctx_sw, a1 = bitmap, a2 = idle_cnt` | Live scheduler & WFI telemetry snapshot |
| **`12`** | `SYS_STACK_USED` | — | `a0 = bytes_used` | Scans caller's `0xA55AA55A` canary watermark inside `Region 3` |
| **`13`** | `SYS_BLACKBOX_INFO` | — | `a0 = rst_cause, a1 = scratch` | Reads survivable `SYSCTRL.RESET_CAUSE` & `RESET_SCRATCH` |
| **`14`** | `SYS_GET_CYCLES` | — | `a0:a1 = 64b cycles` | Synchronized `rdcycleh`/`rdcycle` 64-bit hardware counter |

---

## 6. Lazy FPU Ownership, Synchronization, Memory Pools & Tickless Idle

- **Lazy `PSW.FPU_EN` (`ENABLE_FPU = 1`):** All tasks boot with `EPSW.FPU_EN = 0`. First FP use (`flw`, `fsw`, `OP_FP_R`) traps `EXC_ILLEGAL_INSTR (2)`. `trap_entry.s` swaps only the outgoing `g_fpu_owner_tcb`'s `136 B` (`f0..f31` + `FCSR`) inside the `16`-slot `g_fpu_ctx_pool`, loads the incoming task's state, sets `EPSW.FPU_EN = 1`, and `eret` re-executes the instruction transparently.
- **Priority-Inheritance Mutex (`plasma_sync.c`):** Uses `LR.W.AQ`/`SC.W.RL` fast-path and raises a lower-priority owner to the highest waiting task's priority (`owner_orig_prio` restored on unlock) to bound priority inversion.
- **Fixed-Block Slab Pool (`plasma_mem.c`):** `O(1)` 64-block bitmap allocator rejecting double-free (`PLASMA_ERR_INVAL`) and misaligned pointers in constant time.
- **Tickless `WFI` Idle (`plasma_sched.c`):** Programs `TIMECMP` glitch-free (`LO = 0xFFFFFFFF -> HI -> LO`) for `min(sleeping_tasks, software_timers)` and enters clock-gated `wfi`.
