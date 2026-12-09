/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_THREAD_H
#define PROVEN_THREAD_H

#include "proven/types.h"
#include "proven/error.h"
#include "proven/time.h"
#include <stdatomic.h>

/**
 * @file thread.h
 * @brief Threads, a mutex, a condition and once (RFC-0063).
 *
 * The objects hold everything: nothing here allocates. So none may be copied or moved while it is in
 * use - a thread from create to join, a mutex and a condition from init to destroy.
 *
 * A wrong use of a lock - unlocking what is not held, waiting without it - is a mistake of the program
 * that no error value could mend: it is proven_panic where it is seen (always in a build without NDEBUG
 * or with PROVEN_HARDENED; otherwise as far as the system says). Atomics are C's <stdatomic.h>, and a
 * thread's own variables C's `thread_local`. Hosted only.
 */

// -------------------------------------------------------------
// Threads
// -------------------------------------------------------------

/** @brief What a thread runs. Its end is the thread's. */
typedef void (*proven_thread_fn)(void *ctx);

/** @brief A thread. Zero-initialise it. The fields are the library's. */
typedef struct {
    proven_thread_fn fn;
    void *ctx;
    struct { void (*run)(void *arg); void *arg; } start;
    proven_uintptr_t os;
    char name[16];
    bool running;
} proven_thread_t;

/** @brief Zero-initialise it and set what applies. */
typedef struct {
    proven_size_t stack_bytes;     /**< 0: the system's */
    const char *name;              /**< for debuggers, NULL: none; the first 15 bytes are taken */
} proven_thread_options_t;

/**
 * @brief Start a thread that runs fn(ctx). `options` may be NULL.
 * @return PROVEN_ERR_INVALID_ARG; PROVEN_ERR_INVALID_STATE when `t` is running (not joined);
 *         PROVEN_ERR_OUT_OF_BOUNDS for a stack the system will not give; PROVEN_ERR_NOMEM when it
 *         has no more threads.
 */
[[nodiscard]]
proven_err_t proven_thread_create(proven_thread_t *t, const proven_thread_options_t *options, proven_thread_fn fn, void *ctx);

/**
 * @brief Wait for its end. Every thread created is joined, once: there is no detaching.
 * @return PROVEN_ERR_INVALID_STATE when it was never created, is joined already, or is the caller;
 *         PROVEN_ERR_INVALID_ARG.
 */
[[nodiscard]]
proven_err_t proven_thread_join(proven_thread_t *t);

/** @brief Let another thread run, if one waits to. */
void proven_thread_yield(void);

/** @brief How many threads the machine runs at once: at least 1. */
[[nodiscard]]
proven_size_t proven_thread_hardware_count(void);

// -------------------------------------------------------------
// Mutex
// -------------------------------------------------------------

/** @brief A lock one thread holds at a time; not recursive. Opaque, in place. */
typedef struct { _Alignas(8) unsigned char os[72]; } proven_mutex_t;

/** @return PROVEN_ERR_NOMEM, PROVEN_ERR_INVALID_ARG. On Windows it does not fail. */
[[nodiscard]]
proven_err_t proven_mutex_init(proven_mutex_t *m);
/** @brief Nobody holds it or waits for it. NULL is accepted. */
void proven_mutex_destroy(proven_mutex_t *m);
void proven_mutex_lock(proven_mutex_t *m);
/** @brief Whether it was free and is now held. */
[[nodiscard]]
bool proven_mutex_try_lock(proven_mutex_t *m);
void proven_mutex_unlock(proven_mutex_t *m);

// -------------------------------------------------------------
// Condition
// -------------------------------------------------------------

/** @brief What threads wait at for something the mutex guards to change. Opaque, in place. */
typedef struct { _Alignas(8) unsigned char os[64]; } proven_cond_t;

/** @return PROVEN_ERR_NOMEM, PROVEN_ERR_INVALID_ARG. On Windows it does not fail. */
[[nodiscard]]
proven_err_t proven_cond_init(proven_cond_t *c);
/** @brief Nobody waits at it. NULL is accepted. */
void proven_cond_destroy(proven_cond_t *c);

/** @brief Unlock `m`, wait to be woken, lock it again. A wake may come with nothing changed: wait in a
 *         loop, `while (!ready) proven_cond_wait(&c, &m);`. */
void proven_cond_wait(proven_cond_t *c, proven_mutex_t *m);
/** @brief The same until a time of proven_time_monotonic_now's at the latest. False when that time has
 *         come; the mutex is held again either way. */
[[nodiscard]]
bool proven_cond_wait_until(proven_cond_t *c, proven_mutex_t *m, proven_time_t monotonic);
/** @brief Wake one that waits, or all. With the mutex held or not. */
void proven_cond_signal(proven_cond_t *c);
void proven_cond_broadcast(proven_cond_t *c);

// -------------------------------------------------------------
// Once
// -------------------------------------------------------------

/** @brief Zero-initialise it (a static is). */
typedef struct { atomic_uchar state; } proven_once_t;

/** @brief Run fn(ctx) if nobody has: one caller runs it, and no caller returns before it has finished.
 *         `fn` must not call proven_once with the same `o`. */
void proven_once(proven_once_t *o, proven_thread_fn fn, void *ctx);

#endif /* PROVEN_THREAD_H */
