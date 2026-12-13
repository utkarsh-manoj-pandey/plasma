; =============================================================================
; Plasma RTOS - Dual-Board (2 x Sipeed Tang Primer 25K Dock) Framed CRC-32 HIL App
; File: apps/plasma_dual_hil/app_dual_hil.s
;
; Runs the IDENTICAL ELF32 image inside User MPU tasks on Board #0 & Board #1:
;   4-word Framed HIL_LINK Protocol (matches include/plasma_drivers.h):
;     W0: (msg_type << 24) | (src_board << 16) | 0x504C  ("PL" magic)
;     W1: sequence number (1)
;     W2: 32-bit payload (Board #0 sends 0xA55A0001; Board #1 echoes 0xA5A500FE)
;     W3: IEEE 802.3 CRC-32 over 12 bytes [W0, W1, W2] (via SYS_CRC32)
; SPDX-License-Identifier: Apache-2.0
; =============================================================================

.equ TASK_FLAG_USER,      0x00
.equ SYS_EXIT,            0
.equ SYS_YIELD,           1
.equ SYS_UART_PUTS,       3
.equ SYS_HIL_SEND,        5
.equ SYS_HIL_RECV,        6
.equ SYS_CRC32,           9
.equ SYS_BOARD_ID,        10

.equ HIL_HDR_PING_B0,     0x0100504C       ; type=0x01, src=0, magic=0x504C
.equ HIL_HDR_PONG_B1,     0x0201504C       ; type=0x02, src=1, magic=0x504C
.equ PING_PAYLOAD,        0xA55A0001
.equ PONG_PAYLOAD,        0xA5A500FE

.text
.global plasma_kernel_main

plasma_kernel_main:
    addi    sp, sp, -16
    sw      ra, 12(sp)

    call    plasma_mpu_init_static
    call    plasma_drv_hil_init

    li      a0, 2500
    call    plasma_sched_init

    la      a0, task_hil_cluster_node
    li      a1, 0
    li      a2, 10
    li      a3, TASK_FLAG_USER
    call    plasma_task_create

    call    plasma_sched_start

; Helper: send 3 words [a0, a1, a2] plus IEEE CRC-32 computed via SYS_CRC32
; Uses 16B user stack scratch at sp
hil_send_crc_frame:
    addi    sp, sp, -32
    sw      ra, 28(sp)
    sw      a0, 0(sp)
    sw      a1, 4(sp)
    sw      a2, 8(sp)

    mv      a0, sp
    li      a1, 12
    syscall SYS_CRC32
    sw      a0, 12(sp)                     ; W3 = CRC-32

    lw      a0, 0(sp)
    syscall SYS_HIL_SEND
    lw      a0, 4(sp)
    syscall SYS_HIL_SEND
    lw      a0, 8(sp)
    syscall SYS_HIL_SEND
    lw      a0, 12(sp)
    syscall SYS_HIL_SEND

    lw      ra, 28(sp)
    addi    sp, sp, 32
    ret

; Helper: blocking-yield receive one 32-bit word from HIL RX FIFO -> a0
hil_recv_word:
1:
    syscall SYS_HIL_RECV                   ; a0 = word, a1 = valid
    bnez    a1, 2f
    syscall SYS_YIELD
    j       1b
2:
    ret

; Helper: receive 4 words into a0 buffer [16B] and verify CRC-32 -> a0=1 OK, 0 bad
hil_recv_verify_frame:
    addi    sp, sp, -32
    sw      ra, 28(sp)
    sw      s0, 24(sp)
    mv      s0, a0

    call    hil_recv_word
    sw      a0, 0(s0)
    call    hil_recv_word
    sw      a0, 4(s0)
    call    hil_recv_word
    sw      a0, 8(s0)
    call    hil_recv_word
    sw      a0, 12(s0)

    mv      a0, s0
    li      a1, 12
    syscall SYS_CRC32
    lw      t0, 12(s0)
    bne     a0, t0, 1f
    li      a0, 1
    j       2f
1:
    li      a0, 0
2:
    lw      s0, 24(sp)
    lw      ra, 28(sp)
    addi    sp, sp, 32
    ret

task_hil_cluster_node:
    addi    sp, sp, -32
    syscall SYS_BOARD_ID
    bnez    a0, node1_responder

node0_initiator:
    li      a0, HIL_HDR_PING_B0
    li      a1, 1
    li      a2, PING_PAYLOAD
    call    hil_send_crc_frame

    mv      a0, sp
    call    hil_recv_verify_frame
    beqz    a0, hil_fail

    lw      t0, 0(sp)
    li      t1, HIL_HDR_PONG_B1
    bne     t0, t1, hil_fail
    lw      t0, 4(sp)
    li      t1, 1
    bne     t0, t1, hil_fail
    lw      t0, 8(sp)
    li      t1, PONG_PAYLOAD
    bne     t0, t1, hil_fail

    la      a0, msg_node0_pass
    syscall SYS_UART_PUTS
    li      a0, 0
    syscall SYS_EXIT

node1_responder:
    mv      a0, sp
    call    hil_recv_verify_frame
    beqz    a0, hil_fail

    lw      t0, 0(sp)
    li      t1, HIL_HDR_PING_B0
    bne     t0, t1, hil_fail
    lw      t0, 8(sp)
    li      t1, PING_PAYLOAD
    bne     t0, t1, hil_fail

    li      a0, HIL_HDR_PONG_B1
    lw      a1, 4(sp)
    li      a2, PONG_PAYLOAD
    call    hil_send_crc_frame

    la      a0, msg_node1_pass
    syscall SYS_UART_PUTS
    li      a0, 0
    syscall SYS_EXIT

hil_fail:
    li      a0, 95
    syscall SYS_EXIT

.rodata
msg_node0_pass: .asciz "[PLASMA-HIL] Board #0 User MPU Task received CRC32-verified PONG via IRQ7 -> PASS\n"
msg_node1_pass: .asciz "[PLASMA-HIL] Board #1 User MPU Task replied CRC32-verified PONG via IRQ7 -> PASS\n"
