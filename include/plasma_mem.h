/*
 * Plasma RTOS — Deterministic O(1) Fixed-Block Memory Pool (Slab Allocator)
 * Zero heap fragmentation; constant worst-case execution time (WCET).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_MEM_H
#define PLASMA_MEM_H

#include "plasma_types.h"
#include "plasma_sync.h"

#define PLASMA_POOL_MAX_BLOCKS 64u

typedef struct plasma_mem_pool {
    plasma_spinlock_t lock;
    uintptr_t         base_addr;
    uint32_t          block_size;
    uint32_t          num_blocks;
    uint32_t          free_count;
    uint32_t          min_free_watermark;
    void             *free_head;
    uint64_t          alloc_bitmap; /* Guard against double-free & wild pointers */
} plasma_mem_pool_t;

plasma_status_t plasma_pool_init(plasma_mem_pool_t *pool, void *backing_buf,
                                 uint32_t block_size, uint32_t num_blocks);
void           *plasma_pool_alloc(plasma_mem_pool_t *pool);
plasma_status_t plasma_pool_free(plasma_mem_pool_t *pool, void *ptr);
uint32_t        plasma_pool_free_count(const plasma_mem_pool_t *pool);

#endif /* PLASMA_MEM_H */
