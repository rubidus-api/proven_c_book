/* SPDX-License-Identifier: MIT */
/* Shared between fs_ops.c and fs_trash.c (RFC-0078 phase 4). Not installed. */
#ifndef PROVEN_FS_OPS_INTERNAL_H
#define PROVEN_FS_OPS_INTERNAL_H

#include "proven/fs_ops.h"
#include "fs_internal.h"

/* The options in use: the caller's, or the zeroed default. */
const proven_fs_op_opts_t *proven_internal_ops_opts(const proven_fs_op_opts_t *opts);

/* Validate opts: a receipt needs a valid rec_alloc. */
proven_err_t proven_internal_ops_check(const proven_fs_op_opts_t *o);

/* Fill opts->out_rec from `r` (its views are copied into one block from rec_alloc). */
void proven_internal_ops_emit(const proven_fs_op_opts_t *o, const proven_fs_op_record_t *r);

/* `path` split into its directory (`"."` when there is none) and last name; trailing separators
 * ignored. INVALID_ARG when there is no last name (a root, "", ".", ".."). */
proven_err_t proven_internal_ops_split(proven_u8str_view_t path, proven_u8str_view_t *dir, proven_u8str_view_t *name);

/* dir + separator + name, in `alloc`. */
proven_err_t proven_internal_ops_join(proven_allocator_t alloc, proven_u8str_view_t dir, proven_u8str_view_t name,
                                      proven_u8str_t *out);

#endif
