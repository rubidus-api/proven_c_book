/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_SYS_LOCK_H
#define PROVEN_SYS_LOCK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* RFC-0063: threads without a box of their own, and locks in the caller's memory. `os` has the bytes
 * proven/thread.h gives; the sizes are checked where the system's types are known. */

#define PROVEN_SYS_MUTEX_BYTES 72
#define PROVEN_SYS_COND_BYTES 64

typedef enum { PROVEN_SYS_LOCK_OK = 0, PROVEN_SYS_LOCK_NOMEM, PROVEN_SYS_LOCK_RANGE, PROVEN_SYS_LOCK_ERROR } proven_sys_lock_result_t;

/* A thread that calls start->run(start->arg); `start` stays where it is until the thread is joined. *os names
 * the thread until then. */
typedef struct { void (*run)(void *arg); void *arg; } proven_sys_lock_start_t;
proven_sys_lock_result_t proven_sys_lock_thread_start(uintptr_t *os, size_t stack_bytes, const proven_sys_lock_start_t *start);
/* False for the calling thread itself. */
bool proven_sys_lock_thread_join(uintptr_t os);
/* The calling thread's name: at most 15 bytes and a NUL. */
void proven_sys_lock_thread_name(const char *name);
size_t proven_sys_lock_hardware(void);

/* False from the rest: a wrong use (or, from init, no memory). */
bool proven_sys_lock_init(void *os);
void proven_sys_lock_destroy(void *os);
bool proven_sys_lock_take(void *os);
bool proven_sys_lock_try(void *os, bool *got);
bool proven_sys_lock_give(void *os);

bool proven_sys_cond_init(void *os);
void proven_sys_cond_destroy(void *os);
bool proven_sys_cond_wait(void *os, void *lock);
/* *came: the time has. */
bool proven_sys_cond_wait_until(void *os, void *lock, int64_t monotonic_ns, bool *came);
void proven_sys_cond_wake(void *os, bool all);

/* The lock and the condition every proven_once waits at; they need no init. */
void proven_sys_once_lock(void);
void proven_sys_once_unlock(void);
void proven_sys_once_wait(void);
void proven_sys_once_wake(void);

#endif
