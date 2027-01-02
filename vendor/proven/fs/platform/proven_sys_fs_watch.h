/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_SYS_FS_WATCH_H
#define PROVEN_SYS_FS_WATCH_H

#include "proven/fs_watch.h"

#ifndef PROVEN_FREESTANDING

typedef struct proven_sys_fs_watch proven_sys_fs_watch_t;

proven_err_t proven_sys_fs_watch_open(proven_allocator_t alloc, proven_u8str_view_t dir,
                                      bool subtree, proven_size_t buffer_bytes,
                                      proven_size_t max_watches, proven_sys_fs_watch_t **out);
proven_err_t proven_sys_fs_watch_next(proven_sys_fs_watch_t *w, proven_fs_watch_event_t *out);
proven_err_t proven_sys_fs_watch_wait(proven_sys_fs_watch_t *w, proven_time_t until);
void proven_sys_fs_watch_close(proven_sys_fs_watch_t *w);

bool proven_sys_fs_watch_has_buffered(const proven_sys_fs_watch_t *w);
int proven_sys_fs_watch_fd(const proven_sys_fs_watch_t *w);

proven_uintptr_t proven_sys_fs_watch_win_handle(const proven_sys_fs_watch_t *w);
proven_err_t proven_sys_fs_watch_win_take_initial(proven_sys_fs_watch_t *w);
int proven_sys_fs_watch_win_arm(proven_sys_fs_watch_t *w);
void proven_sys_fs_watch_win_complete(proven_sys_fs_watch_t *w, proven_u32 bytes, bool failed);
void proven_sys_fs_watch_win_cancel(proven_sys_fs_watch_t *w);

#endif /* PROVEN_FREESTANDING */
#endif /* PROVEN_SYS_FS_WATCH_H */
