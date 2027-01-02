/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_FS_WATCH_INTERNAL_H
#define PROVEN_FS_WATCH_INTERNAL_H

#include "proven/fs_watch.h"

/*
 * Internal hooks between fs/src/fs_watch.c and net/src/loop_fs_watch.c.
 * net/src/loop_fs_watch.c declares matching extern prototypes directly so proven_net
 * never includes a private header of proven_fs.
 */
bool proven_fs_watch_loop_claim_(proven_fs_watch_t *watch);
void proven_fs_watch_loop_release_(proven_fs_watch_t *watch);
bool proven_fs_watch_has_buffered_(const proven_fs_watch_t *watch);
int proven_fs_watch_fd_(const proven_fs_watch_t *watch);

proven_uintptr_t proven_fs_watch_win_handle_(const proven_fs_watch_t *watch);
proven_err_t proven_fs_watch_win_take_initial_(proven_fs_watch_t *watch);
int proven_fs_watch_win_arm_(proven_fs_watch_t *watch);
void proven_fs_watch_win_complete_(proven_fs_watch_t *watch, proven_u32 bytes, bool failed);
void proven_fs_watch_win_cancel_(proven_fs_watch_t *watch);

#endif /* PROVEN_FS_WATCH_INTERNAL_H */
