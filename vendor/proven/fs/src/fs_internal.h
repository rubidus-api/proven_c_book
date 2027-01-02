/* SPDX-License-Identifier: MIT */
/* Shared by the units of fs/src (RFC-0090): handles, the platform's reasons as public errors, C strings.
 * Not installed. */
#ifndef PROVEN_FS_INTERNAL_H
#define PROVEN_FS_INTERNAL_H

#include "proven/fs.h"
#include "proven/path.h"
#include "../platform/proven_sys_fs.h"

#if defined(_WIN32) || defined(_WIN64)
#define FSI_DIRH_OK(d)  ((d).internal.ptr != NULL)
#define FSI_DIRH_SYS(d) ((proven_sys_dirh_t){ .handle = (d).internal.ptr })
#define FSI_FILE_OK(f)  ((f).internal.ptr != NULL)
#define FSI_FILE_SYS(f) ((proven_sys_file_handle_t){ .handle = (f).internal.ptr })
#define FSI_PATH_STYLE  PROVEN_PATH_STYLE_WINDOWS
#define FSI_PATH_SEP    '\\'
#else
#define FSI_DIRH_OK(d)  ((d).internal.fd > 0)       /* 0 is a zeroed handle: "none" */
#define FSI_DIRH_SYS(d) ((proven_sys_dirh_t){ .fd = (d).internal.fd })
#define FSI_FILE_OK(f)  ((f).internal.fd >= 0)
#define FSI_FILE_SYS(f) ((proven_sys_file_handle_t){ .fd = (f).internal.fd })
#define FSI_PATH_STYLE  PROVEN_PATH_STYLE_POSIX
#define FSI_PATH_SEP    '/'
#endif

static inline proven_fs_dirh_t fsi_dirh(proven_sys_dirh_t h) {
    proven_fs_dirh_t d = {0};
#if defined(_WIN32) || defined(_WIN64)
    d.internal.ptr = h.handle;
#else
    d.internal.fd = h.fd;
#endif
    return d;
}

static inline proven_file_t fsi_file(proven_sys_file_handle_t h) {
    proven_file_t f = {0};
#if defined(_WIN32) || defined(_WIN64)
    f.internal.ptr = h.handle;
#else
    f.internal.fd = h.fd;
#endif
    return f;
}

/* The platform's reason as a public error: the one table. */
static inline proven_err_t fsi_err(proven_sys_fs_open_result_t why) {
    switch (why) {
        case PROVEN_SYS_FS_OPEN_OK:               return PROVEN_OK;
        case PROVEN_SYS_FS_OPEN_NOT_FOUND:        return PROVEN_ERR_NOT_FOUND;
        case PROVEN_SYS_FS_OPEN_DENIED:           return PROVEN_ERR_PERMISSION;
        case PROVEN_SYS_FS_OPEN_BUSY:             return PROVEN_ERR_BUSY;
        case PROVEN_SYS_FS_OPEN_EXISTS:           return PROVEN_ERR_EXISTS;
        /* Nothing failed: the entry is in a state the call does not accept. */
        case PROVEN_SYS_FS_OPEN_NOT_EMPTY:
        case PROVEN_SYS_FS_OPEN_IS_DIR:
        case PROVEN_SYS_FS_OPEN_NOT_DIR:
        case PROVEN_SYS_FS_OPEN_NOT_LINK:         return PROVEN_ERR_INVALID_STATE;
        case PROVEN_SYS_FS_OPEN_CROSS_DEVICE:                               /* no such route: copy instead */
        case PROVEN_SYS_FS_OPEN_UNSUPPORTED:      return PROVEN_ERR_UNSUPPORTED;
        case PROVEN_SYS_FS_OPEN_IS_LINK:          return PROVEN_ERR_IS_LINK;
        case PROVEN_SYS_FS_OPEN_NO_SPACE:         return PROVEN_ERR_NO_SPACE;
        case PROVEN_SYS_FS_OPEN_INVALID_ENCODING: return PROVEN_ERR_INVALID_ENCODING;
        default:                                  return PROVEN_ERR_IO;
    }
}

/* `v` as a NUL-terminated copy in `alloc`. INVALID_ARG when it is empty or has a NUL in it. */
static inline proven_err_t fsi_cstr(proven_allocator_t alloc, proven_u8str_view_t v, char **out) {
    *out = NULL;
    if (!proven_alloc_is_valid(alloc) || v.size == 0 || !v.ptr) return PROVEN_ERR_INVALID_ARG;
    for (proven_size_t i = 0; i < v.size; ++i) if (v.ptr[i] == 0) return PROVEN_ERR_INVALID_ARG;
    proven_size_t cap;
    if (PROVEN_CKD_ADD(&cap, v.size, 1u)) return PROVEN_ERR_OVERFLOW;
    const proven_result_mem_mut_t m = alloc.alloc_fn(alloc.ctx, cap, 1u);
    if (!proven_is_ok(m.err)) return m.err;
    char *s = (char *)m.value.ptr;
    for (proven_size_t i = 0; i < v.size; ++i) s[i] = (char)v.ptr[i];
    s[v.size] = '\0';
    *out = s;
    return PROVEN_OK;
}

static inline void fsi_cstr_free(proven_allocator_t alloc, char *s) {
    if (s) alloc.free_fn(alloc.ctx, s);
}

/* Bytes of `name` to keep for at most `room`, never cutting a UTF-8 character. */
static inline proven_size_t fsi_cut_utf8(proven_u8str_view_t name, proven_size_t room) {
    proven_size_t keep = name.size;
    if (keep > room) {
        keep = room;
        while (keep > 0 && (name.ptr[keep] & 0xC0u) == 0x80u) --keep;
    }
    return keep;
}

/* A name Windows gives to a device, with any extension (path.c). */
bool proven_internal_path_dos_reserved(proven_u8str_view_t name);

#endif
