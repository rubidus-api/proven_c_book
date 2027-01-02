/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_SPSC_H
#define PROVEN_SPSC_H

#include "proven/types.h"
#include "proven/allocator.h"

/**
 * @file spsc.h
 * @brief A fixed-capacity queue two threads share without a lock: one thread pushes, one pops
 *        (single producer, single consumer; RFC-0079 phase 3, D-112).
 *
 * - One allocation, in proven_spsc_create; none after it, no system call, no wait. A full queue
 *   answers PROVEN_ERR_BUSY at once and an empty one PROVEN_ERR_EOF: waiting is the caller's (its
 *   loop, or a condition variable of thread.h).
 * - The producer thread is the only one that calls push and push_n, the consumer thread the only
 *   one that calls pop and pop_n; size_approx is for either. Any other use (two producers, a pop
 *   from the producer while the consumer runs) is a data race. Which thread is which may change
 *   only through a synchronisation of the caller's (a thread join, a mutex).
 * - An element is copied in and out by value; an element pushed is seen whole by the pop that
 *   takes it (release and acquire on the two indexes, each on its own cache line).
 * - It needs lock-free `size_t` atomics. Where the compiler has none (`__STDC_NO_ATOMICS__`, or
 *   `ATOMIC_SIZE_T_LOCK_FREE` not 2) proven_spsc_create answers PROVEN_ERR_UNSUPPORTED and the
 *   rest of proven builds as before; PROVEN_SPSC_LOCK_FREE says which at compile time.
 * - Unlike ring.h, it is not a struct the caller holds: its indexes must not share a cache line
 *   with anything else, so the queue is opaque and lives in its own block.
 */

#if !defined(__STDC_NO_ATOMICS__)
#include <stdatomic.h>
#if defined(ATOMIC_SIZE_T_LOCK_FREE)
#define PROVEN_SPSC_LOCK_FREE (ATOMIC_SIZE_T_LOCK_FREE == 2)
#elif defined(ATOMIC_LLONG_LOCK_FREE) && defined(__SIZEOF_SIZE_T__) && defined(__SIZEOF_LONG_LONG__) && __SIZEOF_SIZE_T__ == __SIZEOF_LONG_LONG__
#define PROVEN_SPSC_LOCK_FREE (ATOMIC_LLONG_LOCK_FREE == 2)
#elif defined(ATOMIC_LONG_LOCK_FREE) && defined(__SIZEOF_SIZE_T__) && defined(__SIZEOF_LONG__) && __SIZEOF_SIZE_T__ == __SIZEOF_LONG__
#define PROVEN_SPSC_LOCK_FREE (ATOMIC_LONG_LOCK_FREE == 2)
#elif defined(ATOMIC_INT_LOCK_FREE) && defined(__SIZEOF_SIZE_T__) && defined(__SIZEOF_INT__) && __SIZEOF_SIZE_T__ == __SIZEOF_INT__
#define PROVEN_SPSC_LOCK_FREE (ATOMIC_INT_LOCK_FREE == 2)
#else
#define PROVEN_SPSC_LOCK_FREE 0
#endif
#else
#define PROVEN_SPSC_LOCK_FREE 0
#endif

/** @brief The largest element: 64 KiB. */
#define PROVEN_SPSC_MAX_ELEM_SIZE ((proven_size_t)65536u)

typedef struct proven_spsc proven_spsc_t;

/**
 * @brief Make a queue of at least `cap` elements of `elem_size` bytes, aligned to `align`.
 *        `cap` is rounded up to a power of two (proven_spsc_capacity says what it became).
 * @param align A power of two up to 4096; each element's slot starts on it (its stride is
 *              `elem_size` rounded up to `align`).
 * @return PROVEN_ERR_INVALID_ARG for a NULL `out`, an invalid allocator, `cap` or `elem_size` 0,
 *         `elem_size` over PROVEN_SPSC_MAX_ELEM_SIZE or a bad `align`; PROVEN_ERR_OVERFLOW when
 *         the rounded capacity or the block does not fit a size; the allocator's error;
 *         PROVEN_ERR_UNSUPPORTED without lock-free atomics. `*out` is NULL on every error.
 */
[[nodiscard]]
proven_err_t proven_spsc_create(proven_allocator_t alloc, proven_size_t cap, proven_size_t elem_size,
                                proven_size_t align, proven_spsc_t **out);

/** @brief Free the queue through the allocator it was made with. NULL is nothing. Neither thread
 *         may be using it. */
void proven_spsc_destroy(proven_spsc_t *q);

/** @brief Producer: copy one element in. PROVEN_ERR_BUSY when full; PROVEN_ERR_INVALID_ARG for a
 *         NULL argument. */
[[nodiscard]]
proven_err_t proven_spsc_push(proven_spsc_t *q, const void *elem);

/** @brief Producer: copy in as many of the `n` elements at `elems` as there is room for, in order;
 *         the count copied (0 when full or on a NULL argument with n > 0). */
[[nodiscard]]
proven_size_t proven_spsc_push_n(proven_spsc_t *q, const void *elems, proven_size_t n);

/** @brief Consumer: take the oldest element into `out` (NULL: drop it). PROVEN_ERR_EOF when empty;
 *         PROVEN_ERR_INVALID_ARG for a NULL queue. */
[[nodiscard]]
proven_err_t proven_spsc_pop(proven_spsc_t *q, void *out);

/** @brief Consumer: take up to `n` elements, oldest first, into `out` (NULL: drop them); the count
 *         taken. */
[[nodiscard]]
proven_size_t proven_spsc_pop_n(proven_spsc_t *q, void *out, proven_size_t n);

/** @brief Either thread: how many elements are in it, as of some moment during the call (exact
 *         when the other thread is idle); 0 for NULL. */
[[nodiscard]]
proven_size_t proven_spsc_size_approx(const proven_spsc_t *q);

/** @brief The capacity, a power of two; 0 for NULL. */
[[nodiscard]]
proven_size_t proven_spsc_capacity(const proven_spsc_t *q);

#endif /* PROVEN_SPSC_H */
