/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_FS_SCOPE_INTERNAL_H
#define PROVEN_FS_SCOPE_INTERNAL_H

/* Internal to proven_fs: what the scoped forms of fs_ops.h need from fs_scope.c. */

#include "proven/fs_scope.h"

/*
 * Resolve `rel` under `scope` to its parent directory and last name: the capabilities in `caps`
 * must all be allowed, every directory on the way is checked against the scope's rules as
 * proven_fs_scope_open_dir checks it, and an existing last entry against NO_HARDLINKED_FILES and
 * NO_CROSS_MOUNT. `*parent` is the caller's to close; `leaf` (PROVEN_FS_NAME_MAX + 1 bytes) gets
 * the name, not followed. An empty `rel`, or one naming the root, is PROVEN_ERR_INVALID_ARG.
 */
[[nodiscard]]
proven_err_t proven_internal_scope_parent(const proven_fs_scope_t *scope, proven_u8str_view_t rel, proven_u32 caps,
                                          proven_fs_dirh_t *parent, proven_byte_t *leaf, proven_size_t *leaf_len,
                                          proven_fs_deny_reason_t *deny);

/* PROVEN_OK when `scope` allows every capability in `caps`; else PERMISSION with the deny set. */
[[nodiscard]]
proven_err_t proven_internal_scope_caps(const proven_fs_scope_t *scope, proven_u32 caps, proven_fs_deny_reason_t *deny);

#endif
