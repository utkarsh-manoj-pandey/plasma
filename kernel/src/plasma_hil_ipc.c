/*
 * Plasma RTOS — Dual-Board HIL_LINK Framed IPC Protocol with IEEE 802.3 CRC-32
 * SPDX-License-Identifier: Apache-2.0
 */
#include "../../include/plasma_drivers.h"
#include "../../include/plasma_arch.h"

static uint32_t compute_frame_crc(const plasma_hil_frame_t *f) {
    uint8_t buf[12];
    uint32_t w0 = ((uint32_t)f->magic) | ((uint32_t)f->src_board << 16) | ((uint32_t)f->msg_type << 24);
    buf[0]  = (uint8_t)(w0 & 0xFFu);
    buf[1]  = (uint8_t)((w0 >> 8) & 0xFFu);
    buf[2]  = (uint8_t)((w0 >> 16) & 0xFFu);
    buf[3]  = (uint8_t)((w0 >> 24) & 0xFFu);
    buf[4]  = (uint8_t)(f->seq_num & 0xFFu);
    buf[5]  = (uint8_t)((f->seq_num >> 8) & 0xFFu);
    buf[6]  = (uint8_t)((f->seq_num >> 16) & 0xFFu);
    buf[7]  = (uint8_t)((f->seq_num >> 24) & 0xFFu);
    buf[8]  = (uint8_t)(f->payload & 0xFFu);
    buf[9]  = (uint8_t)((f->payload >> 8) & 0xFFu);
    buf[10] = (uint8_t)((f->payload >> 16) & 0xFFu);
    buf[11] = (uint8_t)((f->payload >> 24) & 0xFFu);
    return plasma_crc32_compute(buf, sizeof(buf));
}

plasma_status_t plasma_hil_send_frame(uint8_t msg_type, uint32_t seq, uint32_t payload) {
    plasma_hil_frame_t f;
    uint32_t w0;
    plasma_soc_caps_t caps;
    plasma_soc_discover(&caps);

    f.magic = PLASMA_HIL_FRAME_MAGIC;
    f.src_board = (uint8_t)(caps.board_id & 0xFFu);
    f.msg_type = msg_type;
    f.seq_num = seq;
    f.payload = payload;
    f.crc32 = compute_frame_crc(&f);

    w0 = ((uint32_t)f.magic) | ((uint32_t)f.src_board << 16) | ((uint32_t)f.msg_type << 24);
    if (plasma_hil_send_word(w0) != PLASMA_OK) { return PLASMA_ERR_BUSY; }
    if (plasma_hil_send_word(f.seq_num) != PLASMA_OK) { return PLASMA_ERR_BUSY; }
    if (plasma_hil_send_word(f.payload) != PLASMA_OK) { return PLASMA_ERR_BUSY; }
    if (plasma_hil_send_word(f.crc32) != PLASMA_OK) { return PLASMA_ERR_BUSY; }
    return PLASMA_OK;
}

plasma_status_t plasma_hil_recv_frame(plasma_hil_frame_t *out_frame) {
    uint32_t w0 = 0u, w1 = 0u, w2 = 0u, w3 = 0u;
    if (out_frame == NULL) {
        return PLASMA_ERR_INVAL;
    }
    if (plasma_hil_recv_word(&w0) != PLASMA_OK) { return PLASMA_ERR_EMPTY; }
    if (plasma_hil_recv_word(&w1) != PLASMA_OK) { return PLASMA_ERR_EMPTY; }
    if (plasma_hil_recv_word(&w2) != PLASMA_OK) { return PLASMA_ERR_EMPTY; }
    if (plasma_hil_recv_word(&w3) != PLASMA_OK) { return PLASMA_ERR_EMPTY; }

    out_frame->magic     = (uint16_t)(w0 & 0xFFFFu);
    out_frame->src_board = (uint8_t)((w0 >> 16) & 0xFFu);
    out_frame->msg_type  = (uint8_t)((w0 >> 24) & 0xFFu);
    out_frame->seq_num   = w1;
    out_frame->payload   = w2;
    out_frame->crc32     = w3;

    if (out_frame->magic != PLASMA_HIL_FRAME_MAGIC) {
        return PLASMA_ERR_INVAL;
    }
    if (compute_frame_crc(out_frame) != out_frame->crc32) {
        return PLASMA_ERR_CRC;
    }
    return PLASMA_OK;
}
