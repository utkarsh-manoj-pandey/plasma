/*
 * Plasma RTOS — Deterministic O(1) Fixed-Block Memory Pool Allocator
 * SPDX-License-Identifier: Apache-2.0
 */
#include "../../include/plasma_mem.h"

plasma_status_t plasma_pool_init(plasma_mem_pool_t *pool, void *backing_buf,
                                 uint32_t block_size, uint32_t num_blocks) {
    uint8_t *cursor;
    uint32_t i;

    if ((pool == NULL) || (backing_buf == NULL) || (num_blocks == 0u) ||
        (num_blocks > PLASMA_POOL_MAX_BLOCKS) || (block_size < sizeof(void *)) ||
        ((block_size & (sizeof(void *) - 1u)) != 0u)) {
        return PLASMA_ERR_INVAL;
    }

    plasma_spin_init(&pool->lock);
    pool->base_addr = (uintptr_t)backing_buf;
    pool->block_size = block_size;
    pool->num_blocks = num_blocks;
    pool->free_count = num_blocks;
    pool->min_free_watermark = num_blocks;
    pool->alloc_bitmap = 0ULL;
    pool->free_head = NULL;

    cursor = (uint8_t *)backing_buf;
    for (i = num_blocks; i > 0u; i--) {
        void **blk = (void **)(cursor + ((i - 1u) * block_size));
        *blk = pool->free_head;
        pool->free_head = blk;
    }
    return PLASMA_OK;
}

void *plasma_pool_alloc(plasma_mem_pool_t *pool) {
    void *blk = NULL;
    if (pool == NULL) {
        return NULL;
    }

    plasma_spin_lock(&pool->lock);
    if (pool->free_head != NULL) {
        uintptr_t offset;
        uint32_t idx;
        blk = pool->free_head;
        pool->free_head = *(void **)blk;
        offset = (uintptr_t)blk - pool->base_addr;
        idx = (uint32_t)(offset / pool->block_size);
        pool->alloc_bitmap |= (1ULL << idx);
        pool->free_count--;
        if (pool->free_count < pool->min_free_watermark) {
            pool->min_free_watermark = pool->free_count;
        }
    }
    plasma_spin_unlock(&pool->lock);
    return blk;
}

plasma_status_t plasma_pool_free(plasma_mem_pool_t *pool, void *ptr) {
    uintptr_t paddr;
    uintptr_t offset;
    uint32_t idx;

    if ((pool == NULL) || (ptr == NULL)) {
        return PLASMA_ERR_INVAL;
    }

    paddr = (uintptr_t)ptr;
    if (paddr < pool->base_addr) {
        return PLASMA_ERR_INVAL;
    }
    offset = paddr - pool->base_addr;
    if ((offset >= (uintptr_t)pool->num_blocks * pool->block_size) ||
        ((offset % pool->block_size) != 0u)) {
        return PLASMA_ERR_INVAL;
    }
    idx = (uint32_t)(offset / pool->block_size);

    plasma_spin_lock(&pool->lock);
    if ((pool->alloc_bitmap & (1ULL << idx)) == 0ULL) {
        plasma_spin_unlock(&pool->lock);
        return PLASMA_ERR_STATE; /* Double free caught deterministically */
    }
    pool->alloc_bitmap &= ~(1ULL << idx);
    *(void **)ptr = pool->free_head;
    pool->free_head = ptr;
    pool->free_count++;
    plasma_spin_unlock(&pool->lock);
    return PLASMA_OK;
}

uint32_t plasma_pool_free_count(const plasma_mem_pool_t *pool) {
    return (pool != NULL) ? pool->free_count : 0u;
}
