/* SPDX-License-Identifier: MIT */
#include "proven/fs_watch.h"

#ifndef PROVEN_FREESTANDING

#include "fs_watch_internal.h"
#include "../platform/proven_sys_fs_watch.h"
#include "proven/align.h"
#include <stddef.h>

struct proven_fs_watch {
    proven_allocator_t alloc;
    proven_sys_fs_watch_t *sys;
    bool attached;
};

static bool watch_dir_valid(proven_u8str_view_t dir) {
    if (dir.size == 0 || !dir.ptr) return false;
    for (proven_size_t i = 0; i < dir.size; ++i) {
        if (dir.ptr[i] == 0) return false;
    }
    return true;
}

proven_result_fs_watch_t proven_fs_watch_open(proven_allocator_t alloc, proven_u8str_view_t dir, bool subtree) {
    proven_fs_watch_options_t opts = { .subtree = subtree };
    return proven_fs_watch_open_ex(alloc, dir, &opts);
}

proven_result_fs_watch_t proven_fs_watch_open_ex(proven_allocator_t alloc, proven_u8str_view_t dir,
                                                 const proven_fs_watch_options_t *options) {
    proven_result_fs_watch_t res = { .err = PROVEN_ERR_INVALID_ARG, .value = (void *)0 };
    if (!proven_alloc_is_valid(alloc) || !watch_dir_valid(dir)) return res;

    bool subtree = false;
    proven_size_t buffer_bytes = PROVEN_FS_WATCH_DEFAULT_BUFFER;
    proven_size_t max_watches = 0;
    if (options) {
        subtree = options->subtree;
        if (options->buffer_bytes != 0) {
            if (options->buffer_bytes < PROVEN_FS_WATCH_MIN_BUFFER) return res;
            buffer_bytes = options->buffer_bytes;
        }
        max_watches = options->max_watches;
    }

    proven_result_mem_mut_t mem = alloc.alloc_fn(alloc.ctx, sizeof(proven_fs_watch_t), alignof(proven_fs_watch_t));
    if (!PROVEN_IS_OK(mem.err)) { res.err = mem.err; return res; }
    if (!mem.value.ptr) { res.err = PROVEN_ERR_NOMEM; return res; }
    proven_fs_watch_t *w = (proven_fs_watch_t *)mem.value.ptr;
    w->alloc = alloc;
    w->sys = (void *)0;
    w->attached = false;

    proven_err_t e = proven_sys_fs_watch_open(alloc, dir, subtree, buffer_bytes, max_watches, &w->sys);
    if (e != PROVEN_OK) {
        alloc.free_fn(alloc.ctx, w);
        res.err = e;
        return res;
    }
    res.err = PROVEN_OK;
    res.value = w;
    return res;
}

proven_err_t proven_fs_watch_next(proven_fs_watch_t *watch, proven_fs_watch_event_t *out) {
    if (!watch || !out || !watch->sys) return PROVEN_ERR_INVALID_ARG;
    *out = (proven_fs_watch_event_t){ 0 };
    return proven_sys_fs_watch_next(watch->sys, out);
}

proven_err_t proven_fs_watch_wait(proven_fs_watch_t *watch, proven_time_t until) {
    if (!watch || !watch->sys) return PROVEN_ERR_INVALID_ARG;
    if (watch->attached) return PROVEN_ERR_BUSY;
    return proven_sys_fs_watch_wait(watch->sys, until);
}

void proven_fs_watch_close(proven_fs_watch_t *watch) {
    if (!watch) return;
    proven_allocator_t alloc = watch->alloc;
    if (watch->sys) {
        proven_sys_fs_watch_close(watch->sys);
        watch->sys = (void *)0;
    }
    alloc.free_fn(alloc.ctx, watch);
}

bool proven_fs_watch_loop_claim_(proven_fs_watch_t *watch) {
    if (!watch || !watch->sys || watch->attached) return false;
    watch->attached = true;
    return true;
}

void proven_fs_watch_loop_release_(proven_fs_watch_t *watch) {
    if (!watch) return;
    watch->attached = false;
}

bool proven_fs_watch_has_buffered_(const proven_fs_watch_t *watch) {
    return watch && watch->sys && proven_sys_fs_watch_has_buffered(watch->sys);
}

int proven_fs_watch_fd_(const proven_fs_watch_t *watch) {
    return (watch && watch->sys) ? proven_sys_fs_watch_fd(watch->sys) : -1;
}

proven_uintptr_t proven_fs_watch_win_handle_(const proven_fs_watch_t *watch) {
    return (watch && watch->sys) ? proven_sys_fs_watch_win_handle(watch->sys) : 0;
}

proven_err_t proven_fs_watch_win_take_initial_(proven_fs_watch_t *watch) {
    return (watch && watch->sys) ? proven_sys_fs_watch_win_take_initial(watch->sys) : PROVEN_ERR_INVALID_ARG;
}

int proven_fs_watch_win_arm_(proven_fs_watch_t *watch) {
    return (watch && watch->sys) ? proven_sys_fs_watch_win_arm(watch->sys) : -1;
}

void proven_fs_watch_win_complete_(proven_fs_watch_t *watch, proven_u32 bytes, bool failed) {
    if (watch && watch->sys) proven_sys_fs_watch_win_complete(watch->sys, bytes, failed);
}

void proven_fs_watch_win_cancel_(proven_fs_watch_t *watch) {
    if (watch && watch->sys) proven_sys_fs_watch_win_cancel(watch->sys);
}

#endif /* PROVEN_FREESTANDING */
