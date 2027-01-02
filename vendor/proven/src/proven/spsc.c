/* SPDX-License-Identifier: MIT */
#include "proven/spsc.h"
#include "proven/align.h"
#include "../../platform/proven_sys_mem.h"

/* RFC-0079 phase 3 (D-112). The producer owns `tail` and its copy of `head`; the consumer owns
 * `head` and its copy of `tail`. Each pair sits on its own line, apart from the fields both only
 * read, so the two threads do not write the same line. The indexes run free: their difference is
 * the count, and `& mask` the slot. 128 bytes, not 64: some processors fetch lines in pairs. */
#define SPSC_LINE 128u

#if PROVEN_SPSC_LOCK_FREE

struct proven_spsc {
    alignas(SPSC_LINE) atomic_size_t tail;   /* producer writes */
    proven_size_t head_seen;                 /* producer's copy of head */
    alignas(SPSC_LINE) atomic_size_t head;   /* consumer writes */
    proven_size_t tail_seen;                 /* consumer's copy of tail */
    alignas(SPSC_LINE) proven_allocator_t alloc;
    proven_byte_t *slots;
    proven_size_t mask;
    proven_size_t elem_size;
    proven_size_t stride;
    proven_size_t block;
    proven_size_t block_align;
};

#endif

proven_err_t proven_spsc_create(proven_allocator_t alloc, proven_size_t cap, proven_size_t elem_size,
                                proven_size_t align, proven_spsc_t **out) {
    if (!out) return PROVEN_ERR_INVALID_ARG;
    *out = NULL;
    if (!proven_alloc_is_valid(alloc) || cap == 0 || elem_size == 0 || elem_size > PROVEN_SPSC_MAX_ELEM_SIZE ||
        !proven_is_pow2(align) || align > 4096u)
        return PROVEN_ERR_INVALID_ARG;
#if PROVEN_SPSC_LOCK_FREE
    proven_size_t n = 1;
    while (n < cap) {
        if (n > ((proven_size_t)-1) / 2u) return PROVEN_ERR_OVERFLOW;
        n *= 2u;
    }
    proven_size_t stride = 0, slots_bytes = 0, block = 0;
    if (PROVEN_CKD_ADD(&stride, elem_size, align - 1u)) return PROVEN_ERR_OVERFLOW;
    stride &= ~(align - 1u);
    const proven_size_t head_bytes = (sizeof(struct proven_spsc) + (SPSC_LINE - 1u)) & ~(proven_size_t)(SPSC_LINE - 1u);
    const proven_size_t block_align = align > SPSC_LINE ? align : SPSC_LINE;
    proven_size_t slots_at = (head_bytes + (block_align - 1u)) & ~(block_align - 1u);
    if (PROVEN_CKD_MUL(&slots_bytes, n, stride) || PROVEN_CKD_ADD(&block, slots_at, slots_bytes)) return PROVEN_ERR_OVERFLOW;
    proven_result_mem_mut_t m = alloc.alloc_fn(alloc.ctx, block, block_align);
    if (!PROVEN_IS_OK(m.err)) return m.err;
    if (!m.value.ptr) return PROVEN_ERR_NOMEM;
    proven_spsc_t *q = (proven_spsc_t *)(void *)m.value.ptr;
    atomic_init(&q->tail, 0);
    atomic_init(&q->head, 0);
    q->head_seen = 0;
    q->tail_seen = 0;
    q->alloc = alloc;
    q->slots = m.value.ptr + slots_at;
    q->mask = n - 1u;
    q->elem_size = elem_size;
    q->stride = stride;
    q->block = block;
    q->block_align = block_align;
    *out = q;
    return PROVEN_OK;
#else
    return PROVEN_ERR_UNSUPPORTED;
#endif
}

#if PROVEN_SPSC_LOCK_FREE

void proven_spsc_destroy(proven_spsc_t *q) {
    if (!q) return;
    proven_allocator_t alloc = q->alloc;
    alloc.free_fn(alloc.ctx, q);
}

/* Room for up to `want` more, from the producer's side: its copy of head first, the real one
 * (acquire: the consumer is done with those slots) only when the copy says too little. */
static proven_size_t spsc_room(proven_spsc_t *q, proven_size_t t, proven_size_t want) {
    const proven_size_t cap = q->mask + 1u;
    proven_size_t room = cap - (t - q->head_seen);
    if (room < want) {
        q->head_seen = atomic_load_explicit(&q->head, memory_order_acquire);
        room = cap - (t - q->head_seen);
    }
    return room;
}

/* How many there are to take, from the consumer's side, the same way. */
static proven_size_t spsc_ready(proven_spsc_t *q, proven_size_t h, proven_size_t want) {
    proven_size_t ready = q->tail_seen - h;
    if (ready < want) {
        q->tail_seen = atomic_load_explicit(&q->tail, memory_order_acquire);
        ready = q->tail_seen - h;
    }
    return ready;
}

proven_err_t proven_spsc_push(proven_spsc_t *q, const void *elem) {
    if (!q || !elem) return PROVEN_ERR_INVALID_ARG;
    const proven_size_t t = atomic_load_explicit(&q->tail, memory_order_relaxed);
    if (spsc_room(q, t, 1u) == 0) return PROVEN_ERR_BUSY;
    proven_sys_mem_copy(q->slots + (t & q->mask) * q->stride, elem, q->elem_size);
    atomic_store_explicit(&q->tail, t + 1u, memory_order_release);
    return PROVEN_OK;
}

proven_size_t proven_spsc_push_n(proven_spsc_t *q, const void *elems, proven_size_t n) {
    if (!q || !elems || n == 0) return 0;
    const proven_size_t t = atomic_load_explicit(&q->tail, memory_order_relaxed);
    const proven_size_t room = spsc_room(q, t, n);
    if (n > room) n = room;
    const proven_byte_t *src = (const proven_byte_t *)elems;
    for (proven_size_t i = 0; i < n; ++i)
        proven_sys_mem_copy(q->slots + ((t + i) & q->mask) * q->stride, src + i * q->elem_size, q->elem_size);
    if (n) atomic_store_explicit(&q->tail, t + n, memory_order_release);
    return n;
}

proven_err_t proven_spsc_pop(proven_spsc_t *q, void *out) {
    if (!q) return PROVEN_ERR_INVALID_ARG;
    const proven_size_t h = atomic_load_explicit(&q->head, memory_order_relaxed);
    if (spsc_ready(q, h, 1u) == 0) return PROVEN_ERR_EOF;
    if (out) proven_sys_mem_copy(out, q->slots + (h & q->mask) * q->stride, q->elem_size);
    atomic_store_explicit(&q->head, h + 1u, memory_order_release);
    return PROVEN_OK;
}

proven_size_t proven_spsc_pop_n(proven_spsc_t *q, void *out, proven_size_t n) {
    if (!q || n == 0) return 0;
    const proven_size_t h = atomic_load_explicit(&q->head, memory_order_relaxed);
    const proven_size_t ready = spsc_ready(q, h, n);
    if (n > ready) n = ready;
    if (out) {
        proven_byte_t *dst = (proven_byte_t *)out;
        for (proven_size_t i = 0; i < n; ++i)
            proven_sys_mem_copy(dst + i * q->elem_size, q->slots + ((h + i) & q->mask) * q->stride, q->elem_size);
    }
    if (n) atomic_store_explicit(&q->head, h + n, memory_order_release);
    return n;
}

proven_size_t proven_spsc_size_approx(const proven_spsc_t *q) {
    if (!q) return 0;
    /* head first: tail read after it is never behind it. A push and a pop between the two reads
     * can make the difference pass the capacity, so it is clamped. */
    const proven_size_t h = atomic_load_explicit(&q->head, memory_order_acquire);
    const proven_size_t t = atomic_load_explicit(&q->tail, memory_order_acquire);
    const proven_size_t n = t - h;
    return n > q->mask + 1u ? q->mask + 1u : n;
}

proven_size_t proven_spsc_capacity(const proven_spsc_t *q) { return q ? q->mask + 1u : 0; }

/* Tests only: place both indices near SIZE_MAX so wrap-around across 0 is exercised directly. */
void proven_spsc_set_indices_for_test_(proven_spsc_t *q, proven_size_t start) {
    if (!q) return;
    atomic_store_explicit(&q->tail, start, memory_order_relaxed);
    atomic_store_explicit(&q->head, start, memory_order_relaxed);
    q->head_seen = start;
    q->tail_seen = start;
}

#else /* no lock-free atomics: no queue is ever made */

void proven_spsc_destroy(proven_spsc_t *q) { (void)q; }
proven_err_t proven_spsc_push(proven_spsc_t *q, const void *elem) { (void)q; (void)elem; return PROVEN_ERR_INVALID_ARG; }
proven_size_t proven_spsc_push_n(proven_spsc_t *q, const void *elems, proven_size_t n) { (void)q; (void)elems; (void)n; return 0; }
proven_err_t proven_spsc_pop(proven_spsc_t *q, void *out) { (void)q; (void)out; return PROVEN_ERR_INVALID_ARG; }
proven_size_t proven_spsc_pop_n(proven_spsc_t *q, void *out, proven_size_t n) { (void)q; (void)out; (void)n; return 0; }
proven_size_t proven_spsc_size_approx(const proven_spsc_t *q) { (void)q; return 0; }
proven_size_t proven_spsc_capacity(const proven_spsc_t *q) { (void)q; return 0; }

#endif
