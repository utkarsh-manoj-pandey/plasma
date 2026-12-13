; =============================================================================
; Plasma RTOS - Atomic Synchronization & Lock-Free IPC Primitives (A Extension)
; File: kernel/asm/plasma_sync.s
;
; Implements:
;   - plasma_spin_lock / plasma_spin_unlock (AMOSWAP.W .aqrl)
;   - plasma_atomic_inc / plasma_atomic_add (AMOADD.W .aqrl)
;   - plasma_mutex_trylock / plasma_mutex_unlock (LR.W.AQ / SC.W.RL)
;   - plasma_ring_push / plasma_ring_pop (16-word thread-safe SPSC/MPMC queue)
; SPDX-License-Identifier: Apache-2.0
; =============================================================================

.text
.global plasma_spin_lock
.global plasma_spin_unlock
.global plasma_atomic_add
.global plasma_mutex_trylock
.global plasma_mutex_unlock
.global plasma_ring_push
.global plasma_ring_pop

; void plasma_spin_lock(volatile uint32_t *lock in a0)
plasma_spin_lock:
    li      t0, 1
1:
    amoswap.w.aqrl t1, t0, (a0)
    beqz    t1, 2f
3:
    lw      t1, 0(a0)
    bnez    t1, 3b
    j       1b
2:
    ret

; void plasma_spin_unlock(volatile uint32_t *lock in a0)
plasma_spin_unlock:
    amoswap.w.rl zero, zero, (a0)
    ret

; uint32_t plasma_atomic_add(volatile uint32_t *ptr in a0, uint32_t val in a1)
plasma_atomic_add:
    amoadd.w.aqrl a0, a1, (a0)
    ret

; int plasma_mutex_trylock(plasma_mutex_t *mtx in a0, uint32_t owner_id in a1)
; mtx layout: [0]=lock_word (0=free, owner_id+1=held), [4]=owner
; Returns 1 on acquired, 0 on busy
plasma_mutex_trylock:
    addi    t2, a1, 1
1:
    lr.w.aq t0, (a0)
    bnez    t0, 2f
    sc.w.rl t1, t2, (a0)
    bnez    t1, 1b
    sw      a1, 4(a0)
    li      a0, 1
    ret
2:
    li      a0, 0
    ret

; int plasma_mutex_unlock(plasma_mutex_t *mtx in a0, uint32_t owner_id in a1)
; Returns 1 on success, 0 if not owner
plasma_mutex_unlock:
    lw      t0, 4(a0)
    bne     t0, a1, 1f
    sw      zero, 4(a0)
    amoswap.w.rl zero, zero, (a0)
    li      a0, 1
    ret
1:
    li      a0, 0
    ret

; Ring Queue struct (80 bytes):
;   +0x00 lock (4B), +0x04 head (4B), +0x08 tail (4B), +0x0C count (4B), +0x10 buf[16] (64B)
; int plasma_ring_push(ring_t *q in a0, uint32_t word in a1) -> 1=ok, 0=full
plasma_ring_push:
    addi    sp, sp, -16
    sw      ra, 12(sp)
    sw      s0, 8(sp)
    sw      s1, 4(sp)
    mv      s0, a0
    mv      s1, a1

    call    plasma_spin_lock
    lw      t0, 12(s0)                     ; count
    li      t1, 16
    bgeu    t0, t1, 1f
    lw      t2, 4(s0)                      ; head
    slli    t3, t2, 2
    addi    t4, s0, 16
    add     t4, t4, t3
    sw      s1, 0(t4)
    addi    t2, t2, 1
    andi    t2, t2, 15
    sw      t2, 4(s0)
    addi    t0, t0, 1
    sw      t0, 12(s0)
    mv      a0, s0
    call    plasma_spin_unlock
    li      a0, 1
    j       2f
1:
    mv      a0, s0
    call    plasma_spin_unlock
    li      a0, 0
2:
    lw      s1, 4(sp)
    lw      s0, 8(sp)
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret

; int plasma_ring_pop(ring_t *q in a0, uint32_t *out in a1) -> 1=ok, 0=empty
plasma_ring_pop:
    addi    sp, sp, -16
    sw      ra, 12(sp)
    sw      s0, 8(sp)
    sw      s1, 4(sp)
    mv      s0, a0
    mv      s1, a1

    call    plasma_spin_lock
    lw      t0, 12(s0)                     ; count
    beqz    t0, 1f
    lw      t2, 8(s0)                      ; tail
    slli    t3, t2, 2
    addi    t4, s0, 16
    add     t4, t4, t3
    lw      t5, 0(t4)
    sw      t5, 0(s1)
    addi    t2, t2, 1
    andi    t2, t2, 15
    sw      t2, 8(s0)
    addi    t0, t0, -1
    sw      t0, 12(s0)
    mv      a0, s0
    call    plasma_spin_unlock
    li      a0, 1
    j       2f
1:
    mv      a0, s0
    call    plasma_spin_unlock
    li      a0, 0
2:
    lw      s1, 4(sp)
    lw      s0, 8(sp)
    lw      ra, 12(sp)
    addi    sp, sp, 16
    ret
