/* SPDX-License-Identifier: MIT */
#include "proven/thread.h"
#include "proven/panic.h"
#include "../../platform/proven_sys_lock.h"
#include "../../platform/proven_sys_thread.h"

_Static_assert(sizeof(((proven_thread_t *)0)->start) == sizeof(proven_sys_lock_start_t), "the start record is the platform's");
_Static_assert(sizeof(proven_mutex_t) >= PROVEN_SYS_MUTEX_BYTES && sizeof(proven_cond_t) >= PROVEN_SYS_COND_BYTES, "the platform's bytes");

static void thread_run(void *arg) {
    const proven_thread_t *t = arg;
    if (t->name[0]) proven_sys_lock_thread_name(t->name);
    t->fn(t->ctx);
}

proven_err_t proven_thread_create(proven_thread_t *t, const proven_thread_options_t *options, proven_thread_fn fn, void *ctx) {
    if (!t || !fn) return PROVEN_ERR_INVALID_ARG;
    if (t->running) return PROVEN_ERR_INVALID_STATE;
    *t = (proven_thread_t){ .fn = fn, .ctx = ctx, .start = { thread_run, t } };
    if (options && options->name) for (int i = 0; i < 15 && options->name[i]; ++i) t->name[i] = options->name[i];
    t->running = true;                 /* before it starts: nothing of t is written once another thread reads it, but `os` */
    const proven_sys_lock_result_t r = proven_sys_lock_thread_start(&t->os, options ? options->stack_bytes : 0, (const proven_sys_lock_start_t *)(const void *)&t->start);
    if (r == PROVEN_SYS_LOCK_OK) return PROVEN_OK;
    t->running = false;
    return r == PROVEN_SYS_LOCK_RANGE ? PROVEN_ERR_OUT_OF_BOUNDS : PROVEN_ERR_NOMEM;
}

proven_err_t proven_thread_join(proven_thread_t *t) {
    if (!t) return PROVEN_ERR_INVALID_ARG;
    if (!t->running || !proven_sys_lock_thread_join(t->os)) return PROVEN_ERR_INVALID_STATE;
    t->running = false;
    return PROVEN_OK;
}

void proven_thread_yield(void) { proven_sys_thread_yield(); }
proven_size_t proven_thread_hardware_count(void) { return proven_sys_lock_hardware(); }

proven_err_t proven_mutex_init(proven_mutex_t *m) {
    if (!m) return PROVEN_ERR_INVALID_ARG;
    return proven_sys_lock_init(m->os) ? PROVEN_OK : PROVEN_ERR_NOMEM;
}
void proven_mutex_destroy(proven_mutex_t *m) { if (m) proven_sys_lock_destroy(m->os); }
void proven_mutex_lock(proven_mutex_t *m) { if (!m || !proven_sys_lock_take(m->os)) proven_panic("proven_mutex_lock: held by this thread already, or not a mutex"); }
bool proven_mutex_try_lock(proven_mutex_t *m) {
    bool got = false;
    if (!m || !proven_sys_lock_try(m->os, &got)) proven_panic("proven_mutex_try_lock: not a mutex");
    return got;
}
void proven_mutex_unlock(proven_mutex_t *m) { if (!m || !proven_sys_lock_give(m->os)) proven_panic("proven_mutex_unlock: not held by this thread"); }

proven_err_t proven_cond_init(proven_cond_t *c) {
    if (!c) return PROVEN_ERR_INVALID_ARG;
    return proven_sys_cond_init(c->os) ? PROVEN_OK : PROVEN_ERR_NOMEM;
}
void proven_cond_destroy(proven_cond_t *c) { if (c) proven_sys_cond_destroy(c->os); }
void proven_cond_wait(proven_cond_t *c, proven_mutex_t *m) { if (!c || !m || !proven_sys_cond_wait(c->os, m->os)) proven_panic("proven_cond_wait: the mutex is not held by this thread"); }
bool proven_cond_wait_until(proven_cond_t *c, proven_mutex_t *m, proven_time_t monotonic) {
    bool came = false;
    if (!c || !m || !proven_sys_cond_wait_until(c->os, m->os, monotonic, &came)) proven_panic("proven_cond_wait_until: the mutex is not held by this thread");
    return !came;
}
void proven_cond_signal(proven_cond_t *c) { if (c) proven_sys_cond_wake(c->os, false); }
void proven_cond_broadcast(proven_cond_t *c) { if (c) proven_sys_cond_wake(c->os, true); }

enum { ONCE_NEW = 0, ONCE_RUNNING = 1, ONCE_DONE = 2 };

void proven_once(proven_once_t *o, proven_thread_fn fn, void *ctx) {
    if (!o || !fn) return;
    if (atomic_load_explicit(&o->state, memory_order_acquire) == ONCE_DONE) return;
    proven_sys_once_lock();
    while (atomic_load_explicit(&o->state, memory_order_relaxed) == ONCE_RUNNING) proven_sys_once_wait();
    const bool mine = atomic_load_explicit(&o->state, memory_order_relaxed) == ONCE_NEW;
    if (mine) atomic_store_explicit(&o->state, ONCE_RUNNING, memory_order_relaxed);
    proven_sys_once_unlock();
    if (!mine) return;
    fn(ctx);                           /* without the lock: another once may run inside it */
    proven_sys_once_lock();
    atomic_store_explicit(&o->state, ONCE_DONE, memory_order_release);
    proven_sys_once_wake();
    proven_sys_once_unlock();
}
