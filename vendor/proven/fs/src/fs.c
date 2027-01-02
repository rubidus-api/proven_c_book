/* SPDX-License-Identifier: MIT */
#include "proven/fs.h"
#include "fs_internal.h"
#include "../../platform/proven_sys_io.h"
#include "proven/array.h"
#include "proven/algorithm.h"
#include "proven/random.h"
#include "proven/utf.h"
#include "../../platform/proven_sys_time.h"
#include <stdatomic.h>

/* Starting capacity when the source reports no usable size (streams, /proc). */
#define INTERNAL_SLURP_CHUNK ((proven_size_t)65536)

typedef struct {
    proven_err_t err;
    char *value;
} proven_internal_result_cstr_t;

static bool view_has_nul(proven_u8str_view_t view) {
    if (view.size > 0 && !view.ptr) return true;
    for (proven_size_t i = 0; i < view.size; ++i) {
        if (view.ptr[i] == 0) return true;
    }
    return false;
}

static proven_internal_result_cstr_t internal_view_to_cstr(proven_allocator_t scratch, proven_u8str_view_t view) {
    proven_internal_result_cstr_t r = {0};
    r.err = fsi_cstr(scratch, view, &r.value);
    return r;
}

/* The public PROVEN_FS_OWNER_ONLY (1 << 6) is the PAL's PROVEN_SYS_FS_OWNER_ONLY (1 << 7): bit 6 is the
 * PAL's PRIVATE, a staging flag that is a no-op on Windows, so the bit is translated, never passed. */
static int internal_owner_only_flag(int mode) {
    return (mode & PROVEN_FS_OWNER_ONLY) ? ((mode & ~PROVEN_FS_OWNER_ONLY) | PROVEN_SYS_FS_OWNER_ONLY) : mode;
}

/*
 * The body of proven_fs_open, plus PAL-only flags the public mode word cannot carry.
 *
 * PROVEN_SYS_FS_PRIVATE is one of those: it is an internal staging concern, not a new
 * public open mode, and proven_fs_open's own flag validation still rejects anything the
 * public enum does not name.
 */
static proven_result_file_t internal_fs_open_with(proven_allocator_t scratch, proven_u8str_view_t path,
                                                  proven_fs_mode_t mode, int extra_pal_flags) {
    proven_result_file_t res = {0};
    proven_internal_result_cstr_t path_res = internal_view_to_cstr(scratch, path);
    if (!proven_is_ok(path_res.err)) {
        res.err = path_res.err;
        return res;
    }
    char *path_buf = path_res.value;

    int pal_flags = (int)mode;
    const int supported_flags = PROVEN_FS_READ | PROVEN_FS_WRITE | PROVEN_FS_APPEND | PROVEN_FS_CREATE | PROVEN_FS_TRUNC | PROVEN_FS_CREATE_NEW | PROVEN_FS_OWNER_ONLY;
    if ((pal_flags & ~supported_flags) ||
        ((pal_flags & PROVEN_FS_OWNER_ONLY) && !(pal_flags & (PROVEN_FS_CREATE | PROVEN_FS_CREATE_NEW)))) {
        fsi_cstr_free(scratch, path_buf);
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    pal_flags = internal_owner_only_flag(pal_flags);
    if ((pal_flags & PROVEN_FS_APPEND) && (pal_flags & PROVEN_FS_TRUNC)) {
        fsi_cstr_free(scratch, path_buf);
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    if ((pal_flags & PROVEN_FS_TRUNC) && !(pal_flags & (PROVEN_FS_WRITE | PROVEN_FS_APPEND))) {
        fsi_cstr_free(scratch, path_buf);
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    // If no access bits are set, default to READ
    if (!(pal_flags & (PROVEN_FS_READ | PROVEN_FS_WRITE | PROVEN_FS_APPEND))) {
        pal_flags |= PROVEN_FS_READ;
    }

    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_OK;
    proven_sys_file_handle_t sh = proven_sys_fs_open_checked(path_buf, pal_flags | extra_pal_flags, &why);
    fsi_cstr_free(scratch, path_buf);

    /* "It went wrong" is not an answer a caller can act on. These four are: the name is not
     * there, the caller may not, something else holds it right now, or an exclusive create
     * found the name taken. Everything else stays PROVEN_ERR_IO. */
    proven_err_t open_err = PROVEN_ERR_IO;
    switch (why) {
        case PROVEN_SYS_FS_OPEN_NOT_FOUND: open_err = PROVEN_ERR_NOT_FOUND; break;
        case PROVEN_SYS_FS_OPEN_DENIED:    open_err = PROVEN_ERR_PERMISSION; break;
        case PROVEN_SYS_FS_OPEN_BUSY:      open_err = PROVEN_ERR_BUSY; break;
        case PROVEN_SYS_FS_OPEN_EXISTS:    open_err = PROVEN_ERR_EXISTS; break;
        case PROVEN_SYS_FS_OPEN_NO_SPACE:  open_err = PROVEN_ERR_NO_SPACE; break;
        default: break;
    }

#if defined(_WIN32) || defined(_WIN64)
    if (!sh.handle) {
        res.err = open_err;
        return res;
    }
    res.value.internal.ptr = sh.handle;
#else
    if (sh.fd < 0) {
        res.err = open_err;
        return res;
    }
    res.value.internal.fd = sh.fd;
#endif

    res.err = PROVEN_OK;
    return res;
}

proven_result_file_t proven_fs_open(proven_allocator_t scratch, proven_u8str_view_t path, proven_fs_mode_t mode) {
    return internal_fs_open_with(scratch, path, mode, 0);
}

/* Permissions through the OPEN HANDLE. The pathname form has to resolve the name a second
 * time, and a staging file's name is exactly the kind of name that can come to mean
 * something else in between. */
static proven_err_t internal_fchmod(proven_file_t file, proven_fs_perms_t perms) {
#if defined(_WIN32) || defined(_WIN64)
    proven_sys_file_handle_t h = { .handle = file.internal.ptr };
#else
    proven_sys_file_handle_t h = { .fd = file.internal.fd };
#endif
    return proven_sys_fs_fchmod(h, (unsigned int)perms) ? PROVEN_OK : PROVEN_ERR_IO;
}

/* Both are defined further down, next to proven_fs_stat. Declared here because the whole-file
 * replacements above use them, and one rule about protected destinations has to be reachable
 * from every one of them. */
static proven_err_t internal_stat_impl(proven_allocator_t scratch, proven_u8str_view_t path,
                                       proven_fs_stat_t *out_stat, bool *out_missing);
static proven_err_t internal_refuse_if_protected(proven_allocator_t scratch, proven_u8str_view_t path);

proven_err_t proven_fs_close(proven_file_t file) {
#if defined(_WIN32) || defined(_WIN64)
    return proven_sys_fs_close_checked((proven_sys_file_handle_t){ .handle = file.internal.ptr });
#else
    return proven_sys_fs_close_checked((proven_sys_file_handle_t){ .fd = file.internal.fd });
#endif
}

proven_result_size_t proven_fs_read(proven_file_t file, proven_mem_mut_t dest) {
    proven_result_size_t res = {0};
#if defined(_WIN32) || defined(_WIN64)
    if (!file.internal.ptr) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    proven_sys_result_size_t sr = proven_sys_fs_read((proven_sys_file_handle_t){ .handle = file.internal.ptr }, dest.ptr, dest.size);
#else
    if (file.internal.fd < 0) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    proven_sys_result_size_t sr = proven_sys_fs_read((proven_sys_file_handle_t){ .fd = file.internal.fd }, dest.ptr, dest.size);
#endif
    res.err = sr.err;
    res.value = sr.value;
    return res;
}

proven_result_size_t proven_fs_write(proven_file_t file, proven_mem_view_t src) {
    proven_result_size_t res = {0};
#if defined(_WIN32) || defined(_WIN64)
    if (!file.internal.ptr) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    proven_sys_result_size_t sw = proven_sys_fs_write((proven_sys_file_handle_t){ .handle = file.internal.ptr }, src.ptr, src.size);
#else
    if (file.internal.fd < 0) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    proven_sys_result_size_t sw = proven_sys_fs_write((proven_sys_file_handle_t){ .fd = file.internal.fd }, src.ptr, src.size);
#endif
    res.err = sw.err;
    res.value = sw.value;
    return res;
}

proven_err_t proven_fs_write_all(proven_file_t file, proven_mem_view_t src) {
#if defined(_WIN32) || defined(_WIN64)
    if (!file.internal.ptr) return PROVEN_ERR_INVALID_ARG;
#else
    if (file.internal.fd < 0) return PROVEN_ERR_INVALID_ARG;
#endif
    if (src.size > 0 && !src.ptr) return PROVEN_ERR_INVALID_ARG;

    proven_size_t total_written = 0;
    while (total_written < src.size) {
        proven_mem_view_t slice = { .ptr = src.ptr + total_written, .size = src.size - total_written };
        proven_result_size_t r = proven_fs_write(file, slice);
        if (!proven_is_ok(r.err)) return r.err;
        if (r.value == 0) return PROVEN_ERR_IO;
        total_written += r.value;
    }
    return PROVEN_OK;
}

proven_result_size_t proven_fs_size(proven_file_t file) {
    proven_result_size_t res = {0};
#if defined(_WIN32) || defined(_WIN64)
    if (!file.internal.ptr) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    proven_sys_result_size_t sr = proven_sys_fs_size((proven_sys_file_handle_t){ .handle = file.internal.ptr });
#else
    if (file.internal.fd < 0) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    proven_sys_result_size_t sr = proven_sys_fs_size((proven_sys_file_handle_t){ .fd = file.internal.fd });
#endif
    res.err = sr.err;
    res.value = sr.value;
    return res;
}


// -------------------------------------------------------------
// Position, size, and durability
// -------------------------------------------------------------

/* The file and console PALs use the same underlying handle; this is the one place
 * that says so, rather than each entry point re-deriving it. */
static proven_sys_io_handle_t internal_io_handle(proven_file_t file) {
#if defined(_WIN32) || defined(_WIN64)
    return (proven_sys_io_handle_t){ .handle = file.internal.ptr };
#else
    return (proven_sys_io_handle_t){ .fd = file.internal.fd };
#endif
}

static bool internal_file_is_valid(proven_file_t file) {
#if defined(_WIN32) || defined(_WIN64)
    return file.internal.ptr != 0;
#else
    return file.internal.fd >= 0;
#endif
}

proven_result_u64_t proven_fs_seek(proven_file_t file, proven_i64 offset, proven_fs_whence_t whence) {
    if (!internal_file_is_valid(file)) return (proven_result_u64_t){ PROVEN_ERR_INVALID_ARG, 0 };

    int w;
    switch (whence) {
        case PROVEN_FS_SEEK_SET: w = PROVEN_SYS_IO_SEEK_SET; break;
        case PROVEN_FS_SEEK_CUR: w = PROVEN_SYS_IO_SEEK_CUR; break;
        case PROVEN_FS_SEEK_END: w = PROVEN_SYS_IO_SEEK_END; break;
        default: return (proven_result_u64_t){ PROVEN_ERR_INVALID_ARG, 0 };
    }

    proven_sys_result_u64_t r = proven_sys_io_seek(internal_io_handle(file), (int64_t)offset, w);
    return (proven_result_u64_t){ r.err, (proven_u64)r.value };
}

proven_result_u64_t proven_fs_tell(proven_file_t file) {
    return proven_fs_seek(file, 0, PROVEN_FS_SEEK_CUR);
}

proven_err_t proven_fs_truncate(proven_file_t file, proven_u64 length) {
    if (!internal_file_is_valid(file)) return PROVEN_ERR_INVALID_ARG;
    return proven_sys_io_truncate(internal_io_handle(file), (uint64_t)length);
}

proven_result_size_t proven_fs_pread(proven_file_t file, proven_mem_mut_t dest, proven_u64 offset) {
    proven_result_size_t res = {0};
    if (!internal_file_is_valid(file)) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    if (dest.size > 0 && !dest.ptr) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    proven_sys_result_size_t r = proven_sys_io_pread(internal_io_handle(file), dest.ptr, dest.size, (uint64_t)offset);
    res.err = r.err;
    res.value = r.value;
    return res;
}

proven_result_size_t proven_fs_pwrite(proven_file_t file, proven_mem_view_t src, proven_u64 offset) {
    proven_result_size_t res = {0};
    if (!internal_file_is_valid(file)) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    if (src.size > 0 && !src.ptr) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    proven_sys_result_size_t r = proven_sys_io_pwrite(internal_io_handle(file), src.ptr, src.size, (uint64_t)offset);
    res.err = r.err;
    res.value = r.value;
    return res;
}

proven_err_t proven_fs_sync(proven_file_t file) {
    if (!internal_file_is_valid(file)) return PROVEN_ERR_INVALID_ARG;
    return proven_sys_io_sync(internal_io_handle(file));
}

proven_err_t proven_fs_sync_dir(proven_allocator_t scratch, proven_u8str_view_t path) {
#if defined(_WIN32) || defined(_WIN64)
    (void)scratch;
    (void)path;
    /* Windows has no directory handle that can be flushed like this. Say so rather
     * than returning OK and leaving the caller believing the rename is durable. */
    return PROVEN_ERR_UNSUPPORTED;
#else
    /* A directory has to be opened read-only to be fsync'd: opening it for writing
     * is EISDIR. */
    proven_result_file_t d = proven_fs_open(scratch, path, PROVEN_FS_READ);
    if (!proven_is_ok(d.err)) return d.err;

    proven_err_t err = proven_sys_io_sync(internal_io_handle(d.value));
    (void)proven_fs_close(d.value);
    return err;
#endif
}

/*
 * The rename itself, with no policy attached.
 *
 * internal_write_file_atomic uses this one because it has already refused a protected
 * target - before creating anything - and re-asking here would be a second stat on the
 * hot path for an answer it holds.
 */
static proven_err_t internal_rename_raw(proven_allocator_t scratch, proven_u8str_view_t src, proven_u8str_view_t dest) {
    proven_internal_result_cstr_t s_res = internal_view_to_cstr(scratch, src);
    if (!proven_is_ok(s_res.err)) return s_res.err;

    proven_internal_result_cstr_t d_res = internal_view_to_cstr(scratch, dest);
    if (!proven_is_ok(d_res.err)) {
        fsi_cstr_free(scratch, s_res.value);
        return d_res.err;
    }

    proven_sys_fs_rename_result_t kind = proven_sys_fs_rename_checked(s_res.value, d_res.value);
    fsi_cstr_free(scratch, s_res.value);
    fsi_cstr_free(scratch, d_res.value);
    /* "No" is not one answer. A caller who is told PROVEN_ERR_IO cannot tell a protected
     * destination from a broken disk, so it cannot ask the user about the first or retry
     * the second - and on Windows a read-only destination is a refusal a caller runs into
     * routinely, because that platform treats the attribute as one. */
    switch (kind) {
        case PROVEN_SYS_FS_RENAME_OK:     return PROVEN_OK;
        case PROVEN_SYS_FS_RENAME_DENIED: return PROVEN_ERR_PERMISSION;
        case PROVEN_SYS_FS_RENAME_BUSY:   return PROVEN_ERR_BUSY;
        case PROVEN_SYS_FS_RENAME_NOT_FOUND: return PROVEN_ERR_NOT_FOUND;
        case PROVEN_SYS_FS_RENAME_CROSS_DEVICE: return PROVEN_ERR_UNSUPPORTED;
        case PROVEN_SYS_FS_RENAME_NO_SPACE:     return PROVEN_ERR_NO_SPACE;
        default:                          return PROVEN_ERR_IO;
    }
}

proven_err_t proven_fs_rename(proven_allocator_t scratch, proven_u8str_view_t src, proven_u8str_view_t dest) {
    /*
     * A rename REPLACES the destination, so it is a whole-file replacement and it obeys the
     * same rule as the other four. Without this it was the hole straight through them: a
     * caller refused by proven_fs_write_file_atomic got the same result from the rename that
     * function is built on - the protected file replaced, contents and mode both gone - and
     * on POSIX only, because Windows refuses it at the syscall. One line of caller code was
     * all the rule was worth.
     */
    proven_err_t perr = internal_refuse_if_protected(scratch, dest);
    if (!proven_is_ok(perr)) return perr;
    return internal_rename_raw(scratch, src, dest);
}

proven_err_t proven_fs_remove(proven_allocator_t scratch, proven_u8str_view_t path) {
    proven_internal_result_cstr_t p_res = internal_view_to_cstr(scratch, path);
    if (!proven_is_ok(p_res.err)) return p_res.err;

    proven_sys_fs_open_result_t why = proven_sys_fs_remove_checked(p_res.value);
    fsi_cstr_free(scratch, p_res.value);

    /*
     * Removing is NOT covered by the protected-destination rule above, and that is
     * deliberate: deleting a name is a directory operation, and POSIX has never let the
     * file's own mode have a say in it. Refusing here would break ordinary cleanup - a
     * read-only vendored file, a build output - for a rule about writing.
     *
     * The platforms do disagree, and the disagreement is reported rather than hidden:
     * Windows refuses to delete a read-only file, and that comes back as
     * PROVEN_ERR_PERMISSION, not as a bare I/O error a caller cannot act on. A caller who
     * wants the file gone clears the mark first, and now knows to.
     */
    switch (why) {
        case PROVEN_SYS_FS_OPEN_OK:        return PROVEN_OK;
        case PROVEN_SYS_FS_OPEN_NOT_FOUND: return PROVEN_ERR_NOT_FOUND;
        case PROVEN_SYS_FS_OPEN_DENIED:    return PROVEN_ERR_PERMISSION;
        case PROVEN_SYS_FS_OPEN_BUSY:      return PROVEN_ERR_BUSY;
        case PROVEN_SYS_FS_OPEN_NOT_EMPTY: return PROVEN_ERR_INVALID_STATE;   /* a directory with entries */
        default:                           return PROVEN_ERR_IO;
    }
}

/* The platform layer's reason as a public code. One table for the calls below, so that a
 * reason added to one of them cannot be forgotten in another. */
static proven_err_t internal_err_from_refusal(proven_sys_fs_open_result_t why) {
    switch (why) {
        case PROVEN_SYS_FS_OPEN_OK:        return PROVEN_OK;
        case PROVEN_SYS_FS_OPEN_NOT_FOUND: return PROVEN_ERR_NOT_FOUND;
        case PROVEN_SYS_FS_OPEN_DENIED:    return PROVEN_ERR_PERMISSION;
        case PROVEN_SYS_FS_OPEN_BUSY:      return PROVEN_ERR_BUSY;
        case PROVEN_SYS_FS_OPEN_EXISTS:    return PROVEN_ERR_EXISTS;
        /* Not empty: nothing failed, the directory is in a state rmdir does not accept - empty
         * it first. Across file systems: this route does not exist - copy instead. */
        case PROVEN_SYS_FS_OPEN_NOT_EMPTY:    return PROVEN_ERR_INVALID_STATE;
        case PROVEN_SYS_FS_OPEN_CROSS_DEVICE: return PROVEN_ERR_UNSUPPORTED;
        case PROVEN_SYS_FS_OPEN_NO_SPACE:     return PROVEN_ERR_NO_SPACE;
        default:                           return PROVEN_ERR_IO;
    }
}

proven_err_t proven_fs_mkdir(proven_allocator_t scratch, proven_u8str_view_t path) {
    proven_internal_result_cstr_t p_res = internal_view_to_cstr(scratch, path);
    if (!proven_is_ok(p_res.err)) return p_res.err;

    proven_sys_fs_open_result_t why = proven_sys_fs_mkdir_checked(p_res.value);
    fsi_cstr_free(scratch, p_res.value);
    return internal_err_from_refusal(why);
}

/* One level of proven_fs_mkdir_all: PROVEN_OK when `path` is a directory afterwards, whoever
 * made it. mkdir answers EXISTS for a file of that name too - and the root of a Windows drive
 * answers PERMISSION - so a failure is settled by asking what is there, not by its code. */
static proven_err_t internal_mkdir_or_is_dir(proven_allocator_t scratch, proven_u8str_view_t path) {
    proven_err_t err = proven_fs_mkdir(scratch, path);
    if (err == PROVEN_OK || err == PROVEN_ERR_NOT_FOUND || err == PROVEN_ERR_NOMEM) return err;
    proven_fs_stat_t st;
    proven_err_t serr = proven_fs_stat(scratch, path, &st);
    if (serr == PROVEN_OK && st.type == PROVEN_FS_TYPE_DIR) return PROVEN_OK;
    return serr == PROVEN_ERR_NOMEM ? serr : err;   /* not "it exists" when the check could not be made */
}

static bool internal_is_separator(proven_byte_t c);   /* defined with the path helpers below */

proven_err_t proven_fs_mkdir_all(proven_allocator_t scratch, proven_u8str_view_t path) {
    if (path.size == 0 || !path.ptr) return PROVEN_ERR_INVALID_ARG;

    /* "a/b/" names the same directory as "a/b"; a path that is only separators is the root. */
    proven_size_t full = path.size;
    while (full > 1 && internal_is_separator(path.ptr[full - 1])) --full;

    /*
     * Upwards first: try the whole path, and while the answer is "the parent is not there",
     * try the parent. This finds the deepest directory that exists without ever asking about
     * the levels above it - which matters where those cannot be asked about at all: the
     * server and share of a UNC path, a drive prefix, a directory the caller may pass through
     * but not read.
     */
    proven_size_t end = full;
    for (;;) {
        proven_err_t err = internal_mkdir_or_is_dir(scratch, (proven_u8str_view_t){ .ptr = path.ptr, .size = end });
        if (err == PROVEN_OK) break;
        if (err != PROVEN_ERR_NOT_FOUND) return err;
        proven_size_t cut = end;
        while (cut > 0 && !internal_is_separator(path.ptr[cut - 1])) --cut;   /* the last name */
        while (cut > 0 && internal_is_separator(path.ptr[cut - 1])) --cut;    /* its separators */
        if (cut == 0) return PROVEN_ERR_NOT_FOUND;   /* no parent left to try */
        end = cut;
    }

    /* Then downwards, one name at a time, from that directory to the path asked for. */
    while (end < full) {
        while (end < full && internal_is_separator(path.ptr[end])) ++end;
        while (end < full && !internal_is_separator(path.ptr[end])) ++end;
        proven_err_t err = internal_mkdir_or_is_dir(scratch, (proven_u8str_view_t){ .ptr = path.ptr, .size = end });
        if (err != PROVEN_OK) return err;
    }
    return PROVEN_OK;
}

proven_err_t proven_fs_rmdir(proven_allocator_t scratch, proven_u8str_view_t path) {
    proven_internal_result_cstr_t p_res = internal_view_to_cstr(scratch, path);
    if (!proven_is_ok(p_res.err)) return p_res.err;

    proven_sys_fs_open_result_t why = proven_sys_fs_rmdir_checked(p_res.value);
    fsi_cstr_free(scratch, p_res.value);
    return internal_err_from_refusal(why);
}

proven_err_t proven_fs_copy(proven_allocator_t temp_alloc, proven_u8str_view_t src, proven_u8str_view_t dest) {
    if (!proven_alloc_is_valid(temp_alloc)) return PROVEN_ERR_INVALID_ARG;

    // Prevent copying a file to itself (identity check via stat)
    {
        proven_fs_stat_t s_stat, d_stat;
        proven_err_t s_err = proven_fs_stat(temp_alloc, src, &s_stat);
        proven_err_t d_err = proven_fs_stat(temp_alloc, dest, &d_stat);

        // If both exist and point to the same physical file (same dev and inode/fileindex)
        if (proven_is_ok(s_err) && proven_is_ok(d_err)) {
            if (s_stat.dev == d_stat.dev && s_stat.ino == d_stat.ino) {
                // If they are the same file, copying is a no-op that risks truncation if we proceed.
                // We return PROVEN_OK if they are identical as requested by standard behavior (cp fails, but no-op is often acceptable)
                // Actually most 'cp' tools return error if src and dest are same.
                return PROVEN_ERR_INVALID_ARG;
            }
        }
    }

    proven_result_file_t r_res = proven_fs_open(temp_alloc, src, PROVEN_FS_READ);
    if (!proven_is_ok(r_res.err)) return r_res.err;

    /*
     * A destination the caller marked as not-to-be-written is refused, like every other
     * whole-file replacement here. See internal_refuse_if_protected.
     *
     * This used to do the opposite: it made an unwritable destination writable and carried
     * on, because the copy carries the SOURCE's mode across, so copying a 0400 file left a
     * 0400 file and the next copy onto it could not open it - a backup loop that worked
     * once and failed forever after. That was a real problem and this is a real change to
     * how it is solved: the loop now fails on the second run with PROVEN_ERR_PERMISSION
     * instead of the first run silently stripping the destination's protection.
     *
     * Loud and recoverable beats quiet and not. Measured before this changed: copying onto
     * a 0444 file succeeded and left it 0664 - the mark the user set was gone, and nothing
     * anywhere said so. A caller who means to replace a protected file can lift the mark;
     * a caller who did not mean to cannot get the file back.
     */
    {
        proven_err_t perr = internal_refuse_if_protected(temp_alloc, dest);
        if (!proven_is_ok(perr)) {
            (void)proven_fs_close(r_res.value);
            return perr;
        }
    }

    /*
     * Learn the source's mode BEFORE the destination is created, because whether the
     * destination has to be created private depends on it.
     *
     * A destination that does not exist yet used to be created with the process umask and
     * narrowed to 0600 immediately afterwards - and a descriptor opened in between stays
     * readable no matter what the mode becomes later. The narrowing was already the
     * intent; this makes it true from the first instant. An existing destination keeps
     * whatever mode it has: creation flags do not apply to it, and its existing readers
     * are not something this library can revoke.
     */
    proven_fs_stat_t src_stat = {0};
    bool have_src_perms = proven_is_ok(proven_fs_fstat(r_res.value, &src_stat)) &&
                          src_stat.type == PROVEN_FS_TYPE_FILE;

    /* The buffer first: after the open below, the destination's old bytes are gone. */
    proven_size_t buf_size = 4096 * 16;
    proven_result_mem_mut_t m_res = temp_alloc.alloc_fn(temp_alloc.ctx, buf_size, 8);
    if (!proven_is_ok(m_res.err)) {
        (void)proven_fs_close(r_res.value);
        return m_res.err;
    }

    proven_result_file_t w_res = internal_fs_open_with(temp_alloc, dest,
        (proven_fs_mode_t)(PROVEN_FS_WRITE | PROVEN_FS_CREATE | PROVEN_FS_TRUNC),
        have_src_perms ? PROVEN_SYS_FS_PRIVATE : 0);
    if (!proven_is_ok(w_res.err)) {
        temp_alloc.free_fn(temp_alloc.ctx, m_res.value.ptr);
        (void)proven_fs_close(r_res.value);
        return w_res.err;
    }

    /*
     * Take the source's mode, and narrow the destination to owner-only for the duration of
     * the write.
     *
     * A copy used to create the destination with the process umask - so copying a 0600 file
     * produced a 0644 one, and every byte of a private file was world-readable from the
     * moment it was written. `cp` does not do that, and neither should this. Writing under
     * 0600 and setting the real mode at the end means the contents are never visible under
     * a wider mode than the original had, not even briefly, AND the file stays writable
     * while we are writing it.
     *
     * Through the handle, and for a regular file only: the destination may be a device or a FIFO
     * (/dev/null), whose mode is not this copy's to change.
     */
    proven_fs_stat_t dest_stat = {0};
    const bool carry_mode = have_src_perms && proven_is_ok(proven_fs_fstat(w_res.value, &dest_stat)) &&
                            dest_stat.type == PROVEN_FS_TYPE_FILE;
    if (carry_mode) {
        /* An EXISTING destination was not created by the open above, so it still carries
         * its old mode and still needs narrowing here. */
        proven_err_t merr = proven_fs_fchmod(w_res.value, (proven_fs_perms_t)0600u);
        if (!proven_is_ok(merr) && merr != PROVEN_ERR_UNSUPPORTED) {
            temp_alloc.free_fn(temp_alloc.ctx, m_res.value.ptr);
            (void)proven_fs_close(r_res.value);
            (void)proven_fs_close(w_res.value);
            return merr;
        }
    }

    proven_err_t final_err = PROVEN_OK;
    while (true) {
        proven_result_size_t read_bytes = proven_fs_read(r_res.value, m_res.value);
        if (read_bytes.err == PROVEN_ERR_EOF) {
            break;
        }
        if (!proven_is_ok(read_bytes.err) || read_bytes.value == 0) {
            final_err = read_bytes.err;
            break;
        }
        proven_mem_view_t v = { .ptr = m_res.value.ptr, .size = read_bytes.value };
        proven_err_t werr = proven_fs_write_all(w_res.value, v);
        if (!proven_is_ok(werr)) {
            final_err = werr;
            break;
        }
    }

    temp_alloc.free_fn(temp_alloc.ctx, m_res.value.ptr);
    (void)proven_fs_close(r_res.value);   /* a read close cannot lose data */

    /* The real mode goes on now that the bytes are all in. */
    if (proven_is_ok(final_err) && carry_mode) {
        proven_err_t merr = proven_fs_fchmod(w_res.value, src_stat.perms);
        if (!proven_is_ok(merr) && merr != PROVEN_ERR_UNSUPPORTED) final_err = merr;
    }
    {
        /* The destination close CAN: on NFS or over quota this is where the failure
         * appears, and a copy that reports success with a truncated destination is
         * worse than one that fails. */
        proven_err_t cerr = proven_fs_close(w_res.value);
        if (proven_is_ok(final_err) && !proven_is_ok(cerr)) final_err = cerr;
    }

    return final_err;
}

static int compare_fs_entries(const void *a, const void *b) {
    const proven_fs_entry_t *ea = a;
    const proven_fs_entry_t *eb = b;
    // Dirs first, then name
    if (ea->type != eb->type) {
        if (ea->type == PROVEN_FS_TYPE_DIR) return -1;
        if (eb->type == PROVEN_FS_TYPE_DIR) return 1;
    }
    proven_u8str_view_t va = proven_u8str_as_view(&ea->name);
    proven_u8str_view_t vb = proven_u8str_as_view(&eb->name);

    proven_size_t min_len = va.size < vb.size ? va.size : vb.size;
    for (proven_size_t i = 0; i < min_len; ++i) {
        if (va.ptr[i] < vb.ptr[i]) return -1;
        if (va.ptr[i] > vb.ptr[i]) return 1;
    }
    if (va.size < vb.size) return -1;
    if (va.size > vb.size) return 1;
    return 0;
}

/*
 * One directory step with the strict-text rule applied (RFC-0009 D-003): an entry whose name
 * is not valid text is step 2, on every platform. Windows' PAL reports it itself (a lone
 * surrogate); POSIX hands back the kernel's bytes, checked here. Nothing is substituted - a
 * listed name that is not the real one opens a different file, or none.
 */
static int internal_dir_step_text(proven_sys_dir_handle_t dh, proven_sys_dir_entry_t *se) {
    int step = proven_sys_fs_dir_step(dh, se);
    if (step == 1) {
        proven_u8str_view_t name = proven_u8str_view_from_bytes(se->name, se->name_len);
        if (proven_utf8_to_utf16_size(name).err != PROVEN_OK) {
            se->name = NULL;
            se->name_len = 0;
            return 2;
        }
    }
    return step;
}

proven_result_array_t proven_fs_list(proven_allocator_t alloc, proven_u8str_view_t path) {
    proven_result_array_t res = {0};
    proven_internal_result_cstr_t p_res = internal_view_to_cstr(alloc, path);
    if (!proven_is_ok(p_res.err)) {
        res.err = p_res.err;
        return res;
    }

    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_ERROR;
    proven_sys_dir_handle_t dh = proven_sys_fs_dir_open(p_res.value, &why);
    fsi_cstr_free(alloc, p_res.value);

    if (!dh.internal) {
        res.err = fsi_err(why);
        return res;
    }

    proven_result_array_t a_res = PROVEN_ARRAY_INIT(alloc, proven_fs_entry_t, 16);
    if (!proven_is_ok(a_res.err)) {
        proven_sys_fs_dir_close(dh);
        return a_res;
    }

    proven_sys_dir_entry_t se;
    int step;
    while ((step = internal_dir_step_text(dh, &se)) == 1) {
        proven_fs_entry_t entry = {0};
        entry.type = se.is_dir ? PROVEN_FS_TYPE_DIR
                  : se.is_regular ? PROVEN_FS_TYPE_FILE
                  : PROVEN_FS_TYPE_OTHER;
        entry.size = se.size;

        proven_u8str_view_t name_view = proven_u8str_view_from_bytes(se.name, se.name_len);

        proven_result_u8str_t s_res = proven_u8str_create_from_view(alloc, name_view);
        if (!proven_is_ok(s_res.err)) {
            proven_sys_fs_dir_close(dh);
            proven_fs_list_destroy(alloc, &a_res.value);
            res.err = s_res.err;
            return res;
        }
        entry.name = s_res.value;

        proven_err_t push_err = proven_array_push(&a_res.value, &entry);
        if (!proven_is_ok(push_err)) {
            proven_u8str_destroy(alloc, &entry.name);
            proven_sys_fs_dir_close(dh);
            proven_fs_list_destroy(alloc, &a_res.value);
            res.err = push_err;
            return res;
        }
    }
    proven_sys_fs_dir_close(dh);
    if (step != 0) {
        /* Half a listing reported as a whole one is how a backup silently skips files. That
         * includes leaving out an entry whose name is not valid text: the whole list is
         * refused, and proven_fs_dir_next reports such an entry on its own and goes on. */
        proven_fs_list_destroy(alloc, &a_res.value);
        res.err = step == 2 ? PROVEN_ERR_INVALID_ENCODING : PROVEN_ERR_IO;
        return res;
    }

    // Sort entries: directories first, then alphabetical
    proven_array_sort(&a_res.value, compare_fs_entries);

    res.err = PROVEN_OK;
    res.value = a_res.value;
    return res;
}

void proven_fs_list_destroy(proven_allocator_t alloc, proven_array_t *list) {
    if (!list || !list->data) return;
    proven_size_t count = list->len;
    proven_fs_entry_t *entries = (proven_fs_entry_t*)list->data;
    for (proven_size_t i = 0; i < count; ++i) {
        proven_u8str_destroy(alloc, &entries[i].name);
    }
    proven_array_destroy(list);
}

/*
 * Reads `f` to EOF, taking ownership of the caller's `cap`-byte allocation and
 * growing it as needed. On success the returned buffer holds every byte the
 * source produced; on failure the buffer is freed and nothing leaks.
 *
 * Reading to EOF rather than to a pre-measured size is what makes this correct
 * for two cases the size alone cannot express: sources whose size is unknowable
 * up front (pipes, FIFOs, /proc entries, character devices - proven_fs_size
 * reports 0 for anything that is not a regular file), and regular files that
 * grow while they are being read.
 *
 * The caller keeps ownership of `f`; this never closes it.
 */
typedef struct {
    proven_err_t   err;
    proven_byte_t *ptr;
    proven_size_t  len;   /* bytes actually read */
    proven_size_t  cap;   /* live allocation size */
} proven_internal_slurp_t;

static proven_internal_slurp_t internal_read_to_eof(proven_allocator_t alloc,
                                             proven_file_t f,
                                             proven_byte_t *ptr,
                                             proven_size_t cap,
                                             proven_size_t align,
                                             proven_size_t limit) {
    proven_internal_slurp_t res = {0};
    proven_size_t len = 0;

    for (;;) {
        if (len == cap) {
            /* The buffer is exactly full. That is the common case for a regular
             * file whose size we were told, and it does NOT mean there is more
             * to read - but we cannot know that without asking. Ask with a
             * single byte on the stack rather than by doubling the buffer first:
             * growing here would double the allocation for every regular file in
             * existence, purely to discover that the file ended where its size
             * said it would. */
            proven_byte_t probe;
            proven_mem_mut_t one = { .ptr = &probe, .size = 1 };
            proven_result_size_t p = proven_fs_read(f, one);
            if (p.err == PROVEN_ERR_EOF || (proven_is_ok(p.err) && p.value == 0)) break;
            if (!proven_is_ok(p.err)) {
                alloc.free_fn(alloc.ctx, ptr);
                res.err = p.err;
                return res;
            }

            /* The source really does have more than its size promised. Past the
             * caller's bound is the end of it: the bytes are not wanted, and a source
             * that never ends (/dev/zero, a FIFO with a writer that does not stop)
             * would otherwise grow the buffer until the allocator refuses. */
            if (len >= limit) {
                alloc.free_fn(alloc.ctx, ptr);
                res.err = PROVEN_ERR_OUT_OF_BOUNDS;
                return res;
            }
            /* Now grow, and keep the byte the probe already consumed. */
            proven_size_t new_cap;
            if (PROVEN_CKD_MUL(&new_cap, cap, (proven_size_t)2)) {
                if (limit == PROVEN_SIZE_MAX) {
                    alloc.free_fn(alloc.ctx, ptr);
                    res.err = PROVEN_ERR_OVERFLOW;
                    return res;
                }
                new_cap = limit;
            }
            if (new_cap > limit) new_cap = limit;   /* limit > len here, so new_cap > cap */
            proven_result_mem_mut_t grow = alloc.realloc_fn(alloc.ctx, ptr, cap, new_cap, align);
            if (!proven_is_ok(grow.err)) {
                /* realloc is failure-atomic: `ptr` is still the live allocation. */
                alloc.free_fn(alloc.ctx, ptr);
                res.err = grow.err;
                return res;
            }
            ptr = grow.value.ptr;
            cap = new_cap;
            ptr[len++] = probe;
        }

        proven_mem_mut_t slice = { .ptr = ptr + len, .size = cap - len };
        proven_result_size_t r = proven_fs_read(f, slice);
        if (r.err == PROVEN_ERR_EOF) break;
        if (!proven_is_ok(r.err)) {
            alloc.free_fn(alloc.ctx, ptr);
            res.err = r.err;
            return res;
        }
        if (r.value == 0) break;
        len += r.value; /* r.value <= cap - len, so this cannot overflow */
        if (len > limit) {
            alloc.free_fn(alloc.ctx, ptr);
            res.err = PROVEN_ERR_OUT_OF_BOUNDS;
            return res;
        }
    }

    res.err = PROVEN_OK;
    res.ptr = ptr;
    res.len = len;
    res.cap = cap;
    return res;
}

/*
 * Opens `path` and reads it to EOF into an owned buffer.
 *
 * Reading to EOF rather than to a pre-measured size is what makes this correct
 * for two cases a size alone cannot express: sources whose size is unknowable up
 * front (pipes, FIFOs, /proc entries, character devices - proven_fs_size reports
 * 0 for anything that is not a regular file), and regular files that grow while
 * they are being read. proven_fs_size still seeds the initial capacity, so a
 * regular file of known size is read in a single allocation and a single pass.
 */
static proven_internal_slurp_t internal_slurp_path(proven_allocator_t alloc,
                                            proven_u8str_view_t path,
                                            proven_size_t align,
                                            proven_size_t limit) {
    proven_internal_slurp_t res = {0};

    proven_result_file_t f_res = proven_fs_open(alloc, path, PROVEN_FS_READ);
    if (!proven_is_ok(f_res.err)) {
        res.err = f_res.err;
        return res;
    }
    proven_file_t f = f_res.value;

    proven_result_size_t s_res = proven_fs_size(f);
    if (!proven_is_ok(s_res.err)) {
        (void)proven_fs_close(f);
        res.err = s_res.err;
        return res;
    }

    /* A file that says it is larger than the bound is refused before anything is
     * allocated. One whose size lies (/proc, a FIFO) is caught while reading. */
    if (s_res.value > limit) {
        (void)proven_fs_close(f);
        res.err = PROVEN_ERR_OUT_OF_BOUNDS;
        return res;
    }

    proven_size_t cap;
    if (s_res.value == 0) {
        cap = INTERNAL_SLURP_CHUNK;
        if (limit < cap) cap = limit ? limit : 1;
    } else {
        cap = s_res.value;
    }

    proven_result_mem_mut_t m_res = alloc.alloc_fn(alloc.ctx, cap, align);
    if (!proven_is_ok(m_res.err)) {
        (void)proven_fs_close(f);
        res.err = m_res.err;
        return res;
    }

    res = internal_read_to_eof(alloc, f, m_res.value.ptr, cap, align, limit);
    (void)proven_fs_close(f);
    return res;
}

static proven_result_mem_mut_t internal_read_all(proven_allocator_t alloc, proven_u8str_view_t path,
                                                 proven_size_t limit) {
    proven_result_mem_mut_t res = {0};
    if (!proven_alloc_is_valid(alloc)) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }

    proven_internal_slurp_t s = internal_slurp_path(alloc, path, 1, limit);
    if (!proven_is_ok(s.err)) {
        res.err = s.err;
        return res;
    }

    if (s.len == 0) {
        alloc.free_fn(alloc.ctx, s.ptr);
        res.err = PROVEN_OK;
        res.value = (proven_mem_mut_t){ .ptr = (proven_byte_t*)0, .size = 0 };
        return res;
    }

    /* Give back the slack the size estimate over-reserved. A failed shrink is
     * not an error: the larger allocation is still valid and correctly sized. */
    if (s.len < s.cap && alloc.realloc_fn) {
        proven_result_mem_mut_t shrink = alloc.realloc_fn(alloc.ctx, s.ptr, s.cap, s.len, 1);
        if (proven_is_ok(shrink.err)) {
            s.ptr = shrink.value.ptr;
        }
    }

    res.err = PROVEN_OK;
    res.value.ptr = s.ptr;
    res.value.size = s.len;
    return res;
}

proven_result_mem_mut_t proven_fs_read_all(proven_allocator_t alloc, proven_u8str_view_t path) {
    return internal_read_all(alloc, path, PROVEN_SIZE_MAX);
}

proven_result_mem_mut_t proven_fs_read_all_bounded(proven_allocator_t alloc, proven_u8str_view_t path,
                                                   proven_size_t max_bytes) {
    return internal_read_all(alloc, path, max_bytes);
}

proven_result_u8str_t proven_fs_read_all_u8str(proven_allocator_t alloc, proven_u8str_view_t path) {
    proven_result_u8str_t res = {0};
    if (!proven_alloc_is_valid(alloc)) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }

    proven_internal_slurp_t s = internal_slurp_path(alloc, path, PROVEN_DEFAULT_ALIGNMENT, PROVEN_SIZE_MAX);
    if (!proven_is_ok(s.err)) {
        res.err = s.err;
        return res;
    }

    if (s.len == 0) {
        alloc.free_fn(alloc.ctx, s.ptr);
        return res;
    }
    if (s.len < s.cap) {
        /* Give back the slack a chunked read over-reserved. A failed shrink is
         * not an error: the larger allocation is still valid. */
        proven_result_mem_mut_t shrink = alloc.realloc_fn(alloc.ctx, s.ptr, s.cap, s.len, PROVEN_DEFAULT_ALIGNMENT);
        if (proven_is_ok(shrink.err)) {
            s.ptr = shrink.value.ptr;
            s.cap = s.len;
        }
    }

    res.err = PROVEN_OK;
    res.value.borrowed = false;
    res.value.internal.ptr = s.ptr;
    res.value.internal.len = s.len;
    res.value.internal.cap = s.cap;
    return res;
}

proven_err_t proven_fs_write_file(proven_allocator_t scratch, proven_u8str_view_t path, proven_mem_view_t data) {
    if (!proven_alloc_is_valid(scratch)) return PROVEN_ERR_INVALID_ARG;
    if (data.size > 0 && !data.ptr) return PROVEN_ERR_INVALID_ARG;

    proven_result_file_t f_res = proven_fs_open(scratch, path,
        (proven_fs_mode_t)(PROVEN_FS_WRITE | PROVEN_FS_CREATE | PROVEN_FS_TRUNC));
    if (!proven_is_ok(f_res.err)) return f_res.err;

    proven_err_t err = proven_fs_write_all(f_res.value, data);

    /* The close is part of the write. A filesystem that buffered the data and then could
     * not store it says so HERE - and this function used to throw that away and return
     * PROVEN_OK. */
    proven_err_t cerr = proven_fs_close(f_res.value);
    if (proven_is_ok(err)) err = cerr;
    return err;
}

/*
 * Is this destination one the caller has said not to write?
 *
 * The owner-write bit is the only place either platform records that intent: on POSIX it is
 * mode 0200, and on Windows the READONLY attribute is reported through the same bit. A
 * destination without it is protected, and every whole-file replacement in this file
 * refuses one, with PROVEN_ERR_PERMISSION.
 *
 * That rule exists because the three ways of saying "make this file hold these bytes" used
 * to give three different answers on ONE platform, and only one of them respected the mark:
 *
 *   proven_fs_write_file        refused - it opens the destination for writing
 *   proven_fs_write_file_atomic succeeded - rename asks the DIRECTORY for permission,
 *                               not the file, so the mark was never consulted
 *   proven_fs_copy              succeeded AND left the file writable afterwards, because
 *                               it carried the source's mode across
 *
 * The last one is the reason this is a refusal rather than a documented difference: a
 * protection the user set disappeared, and nothing said so. Which of the three a caller
 * happened to use is not a decision about permissions.
 *
 * What this is NOT: a security boundary. The mode is read before the work and acted on
 * after, so a mode that changes in between is not caught, and a caller who owns the file
 * can lift the mark and try again - which is exactly what they should do when they mean it.
 * It is a guard against destroying protected data by accident, and it is honest about
 * being only that.
 */
static proven_err_t internal_refuse_if_protected(proven_allocator_t scratch, proven_u8str_view_t path) {
    proven_fs_stat_t st = {0};
    bool missing = false;
    proven_err_t err = internal_stat_impl(scratch, path, &st, &missing);
    if (!proven_is_ok(err)) return err;
    if (missing) return PROVEN_OK;                       /* nothing there to protect */
    if (st.type != PROVEN_FS_TYPE_FILE) return PROVEN_OK; /* not our business here */
    if ((st.perms & 0200u) == 0u) return PROVEN_ERR_PERMISSION;
    return PROVEN_OK;
}

/* Longest basename most filesystems accept. The temp sibling has to fit too. */
#define INTERNAL_NAME_MAX ((proven_size_t)255)
#define INTERNAL_TMP_TAG_LEN ((proven_size_t)6)      /* ".pvtmp" */
#define INTERNAL_TMP_RAND_LEN ((proven_size_t)13)    /* 64 bits in base 32 (5 bits a character) */
#define INTERNAL_TMP_SUFFIX_LEN (INTERNAL_TMP_TAG_LEN + INTERNAL_TMP_RAND_LEN)   /* no NUL */
#define INTERNAL_TMP_ATTEMPTS 16

/* Lower case only: on a case-insensitive filesystem two suffixes that differ only in case would
 * be one name, and the 64 bits would quietly be fewer. */
static const char internal_tmp_alphabet[] = "0123456789abcdefghijklmnopqrstuv";   /* 32 + NUL */

static bool internal_is_tmp_char(proven_byte_t c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'v');
}

/*
 * 64 bits for one staging name. They come from the library's entropy source, so the name
 * cannot be predicted - a fixed list of names (".pvtmp00" .. ".pvtmp07" until RFC-0009 D-001)
 * let eight crashed writers, or anyone who could write the directory, block every later
 * replacement of the path. A process-wide counter, the clock and an address are mixed in so
 * two attempts still differ if the entropy source fails; the names are then guessable, but a
 * collision costs one more attempt, never a write through someone else's file (CREATE_NEW).
 */
static proven_u64 internal_tmp_bits(const void *salt) {
    static _Atomic proven_u64 counter;
    proven_u64 r = 0;
    if (!proven_random_bytes(&r, sizeof r)) r = 0;
    proven_u64 x = atomic_fetch_add_explicit(&counter, 1, memory_order_relaxed)
                 ^ ((proven_u64)proven_sys_time_now_ns() << 20)
                 ^ (proven_u64)(proven_uintptr_t)salt;
    /* splitmix64 finaliser: spreads the counter and clock over all 64 bits. */
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    x ^= x >> 31;
    return r ^ x;
}

bool proven_fs_is_staging_name(proven_u8str_view_t name) {
    if (name.size > 0 && !name.ptr) return false;
    static const proven_byte_t tag[6] = { '.', 'p', 'v', 't', 'm', 'p' };
    /* Earlier versions used ".pvtmp" and two decimal digits; their leftovers are still ours. */
    for (int form = 0; form < 2; ++form) {
        proven_size_t rand_len = form == 0 ? INTERNAL_TMP_RAND_LEN : 2;
        proven_size_t suffix = INTERNAL_TMP_TAG_LEN + rand_len;
        if (name.size <= suffix) continue;
        const proven_byte_t *s = name.ptr + (name.size - suffix);
        bool ok = true;
        for (proven_size_t i = 0; i < INTERNAL_TMP_TAG_LEN && ok; ++i) ok = s[i] == tag[i];
        for (proven_size_t i = 0; i < rand_len && ok; ++i) {
            proven_byte_t c = s[INTERNAL_TMP_TAG_LEN + i];
            ok = form == 0 ? internal_is_tmp_char(c) : (c >= '0' && c <= '9');
        }
        if (ok) return true;
    }
    return false;
}

/*
 * Writes `data` to a sibling temp file and renames it over `path`.
 *
 * The rename is what readers observe: they see either the whole old file or the
 * whole new one, never a half-written prefix. The temp file is a sibling so the
 * rename stays within one filesystem, which is what makes it atomic.
 *
 * If the target already exists, its permissions are copied onto the temp file
 * before the rename. Without that, the new file would carry the temp file's
 * fresh 0666 & ~umask - so atomically rewriting a 0600 key file would publish it
 * as 0644. A rewrite must not widen access to what it rewrites.
 *
 * This is atomic with respect to concurrent readers, not durable across a power
 * loss - proven exposes no fsync, so the rename may reach the disk before the
 * data does. A caller that needs crash durability needs more than this library
 * currently offers.
 */

/*
 * Does this byte separate path components ON THIS PLATFORM?
 *
 * POSIX says one thing and Windows says another, and the difference is not cosmetic. On
 * POSIX a backslash is an ordinary character in a filename: "a\\b" is one name, not "b"
 * inside "a". Treating it as a separator made a durable write to that file sync
 * "<dir>/a" - which is not its parent. If that name does not exist the write returns an
 * I/O error AFTER the rename has already published the new contents; if it happens to be
 * a directory, the wrong directory is synced and the call reports a durability it did not
 * achieve. Both are worse than not trying.
 *
 * proven_fs_is_absolute deliberately still accepts Windows spellings everywhere: it
 * CLASSIFIES a path that may have come from elsewhere, rather than resolving one on this
 * machine. That is a different question and it keeps its own answer.
 */
static bool internal_is_separator(proven_byte_t c) {
#if defined(_WIN32) || defined(_WIN64)
    return c == (proven_byte_t)'/' || c == (proven_byte_t)'\\';
#else
    return c == (proven_byte_t)'/';
#endif
}

/* The directory a path lives in - "." when the path has no separator. Used to sync
 * the directory after a rename, which is the only thing that makes the rename
 * itself survive a power cut. */
static proven_u8str_view_t internal_parent_dir(proven_u8str_view_t path) {
    proven_size_t cut = PROVEN_INDEX_NOT_FOUND;
    for (proven_size_t i = 0; i < path.size; ++i) {
        if (internal_is_separator(path.ptr[i])) cut = i;
    }
    if (cut == PROVEN_INDEX_NOT_FOUND) return PROVEN_LIT(".");
    if (cut == 0) return PROVEN_LIT("/");           /* "/foo" -> the root */
#if defined(_WIN32) || defined(_WIN64)
    /* "C:\\foo" -> "C:\\": the separator after a drive letter IS the root and cannot be
     * trimmed away, or the parent becomes the drive-relative current directory, which is a
     * different place. UNC and extended-length prefixes are not modelled here; on Windows
     * proven_fs_sync_dir is PROVEN_ERR_UNSUPPORTED, so this feeds only the staging-name
     * basename, where a too-long name is refused rather than mis-resolved. */
    if (cut == 2 && path.ptr[1] == (proven_byte_t)':') {
        return (proven_u8str_view_t){ .ptr = path.ptr, .size = 3 };
    }
#endif
    return (proven_u8str_view_t){ .ptr = path.ptr, .size = cut };
}

static proven_err_t internal_write_file_atomic(proven_allocator_t scratch, proven_u8str_view_t path, proven_mem_view_t data, bool durable) {
    if (!proven_alloc_is_valid(scratch)) return PROVEN_ERR_INVALID_ARG;
    if (data.size > 0 && !data.ptr) return PROVEN_ERR_INVALID_ARG;
    if (path.size == 0 || !path.ptr) return PROVEN_ERR_INVALID_ARG;
    if (view_has_nul(path)) return PROVEN_ERR_INVALID_ARG;

    /* The temp name is "<path>.pvtmp" and 13 random characters. A basename may legally run right up to
     * NAME_MAX, and write_file would accept it - so trim the copied basename by
     * however much the suffix needs rather than producing a name the filesystem
     * will reject. The trimmed stem is only ever a temp file, and CREATE_NEW
     * still guarantees we never open one somebody else owns. */
    proven_size_t stem = path.size;
    proven_size_t name_start = 0;
    for (proven_size_t i = 0; i < path.size; ++i) {
        if (internal_is_separator(path.ptr[i])) name_start = i + 1;
    }
    proven_size_t name_len = path.size - name_start;
    if (name_len + INTERNAL_TMP_SUFFIX_LEN > INTERNAL_NAME_MAX) {
        stem = name_start + fsi_cut_utf8((proven_u8str_view_t){ .ptr = path.ptr + name_start, .size = name_len },
                                         INTERNAL_NAME_MAX - INTERNAL_TMP_SUFFIX_LEN);
    }

    proven_size_t tmp_cap;
    if (PROVEN_CKD_ADD(&tmp_cap, stem, INTERNAL_TMP_SUFFIX_LEN + 1)) return PROVEN_ERR_OVERFLOW;

    proven_result_mem_mut_t tmp_mem = scratch.alloc_fn(scratch.ctx, tmp_cap, 1);
    if (!proven_is_ok(tmp_mem.err)) return tmp_mem.err;
    proven_byte_t *tmp = tmp_mem.value.ptr;
    for (proven_size_t i = 0; i < stem; ++i) tmp[i] = path.ptr[i];

    proven_u8str_view_t tmp_view = { .ptr = tmp, .size = stem + INTERNAL_TMP_SUFFIX_LEN };

    /* Read the target's permissions before we create anything, so we can carry
     * them across. A missing target is fine: then the temp's own fresh mode is
     * the right answer, exactly as it would be for write_file.
     *
     * A FAILED lookup is not fine, and it is not the same thing. If we cannot tell what
     * we are about to overwrite, we do not know whether the bytes we are about to write
     * need protecting - so we stop here, before creating anything, rather than guess a
     * default mode for a file that may well be private. */
    proven_fs_stat_t target = {0};
    bool target_missing = false;
    {
        /* Before ANY of this: if the caller marked the destination as not to be written,
         * that is the answer. Refusing here means no staging file is created, nothing is
         * renamed, and the protected file is untouched. */
        proven_err_t perr = internal_refuse_if_protected(scratch, path);
        if (!proven_is_ok(perr)) {
            scratch.free_fn(scratch.ctx, tmp);
            return perr;
        }

        proven_err_t serr = internal_stat_impl(scratch, path, &target, &target_missing);
        if (!proven_is_ok(serr)) {
            scratch.free_fn(scratch.ctx, tmp);
            return serr;
        }
    }
    bool have_target_perms = !target_missing && target.type == PROVEN_FS_TYPE_FILE;

    proven_result_file_t f_res = {0};
    f_res.err = PROVEN_ERR_EXISTS;

    /* Only a collision is worth another attempt: a random name that is taken is someone
     * else's staging file (or a planted one), and the next random name will not be. Any
     * other failure - no write permission on the directory, a missing directory - would
     * fail the same way every time, so it is returned at once. Sixteen collisions in a row
     * on 64 random bits do not happen by chance; that is PROVEN_ERR_EXISTS. */
    for (int attempt = 0; attempt < INTERNAL_TMP_ATTEMPTS; ++attempt) {
        proven_byte_t *s = tmp + stem;
        s[0] = '.'; s[1] = 'p'; s[2] = 'v'; s[3] = 't'; s[4] = 'm'; s[5] = 'p';
        proven_u64 bits = internal_tmp_bits(tmp);
        for (proven_size_t i = 0; i < INTERNAL_TMP_RAND_LEN; ++i) {
            s[INTERNAL_TMP_TAG_LEN + i] = (proven_byte_t)internal_tmp_alphabet[bits & 31u];
            bits >>= 5;
        }
        s[INTERNAL_TMP_SUFFIX_LEN] = 0;

        /*
         * PRIVATE when we are carrying an existing target's mode across: the staging file
         * then holds the payload under 0600 from its first instant, and the target's own
         * mode goes on through the open handle further down. Without it the file is born
         * 0666 & ~umask - 0644 under the usual umask - and a chmod a moment later cannot
         * revoke a descriptor another user opened in between. That is the whole defect:
         * open descriptors are not re-checked against the mode.
         *
         * For a target that does not exist there is nothing to protect that the finished
         * file will not publish anyway, so the default creation mode stays what it has
         * always been. Changing THAT is a permissions-policy decision, not a bug fix.
         */
        int private_flag = have_target_perms ? PROVEN_SYS_FS_PRIVATE : 0;
        f_res = internal_fs_open_with(scratch, tmp_view,
            (proven_fs_mode_t)(PROVEN_FS_WRITE | PROVEN_FS_CREATE_NEW), private_flag);
        if (f_res.err != PROVEN_ERR_EXISTS) break;
    }
    if (!proven_is_ok(f_res.err)) {
        scratch.free_fn(scratch.ctx, tmp);
        return f_res.err;
    }

    /*
     * Put the mode on the temp BEFORE writing a single byte of the payload, and put it on
     * through the OPEN HANDLE.
     *
     * Two different windows, and they need both halves. Creating the file private (see the
     * open above) closes the instant between creation and the first mode change - the one
     * a chmod can never close afterwards, because an already-open descriptor is not
     * re-checked against the mode. Setting the target's mode before the payload closes the
     * duration of the write itself: on a filesystem whose inherited ACLs widen every new
     * file regardless of the mode asked for, the creation flag alone does not hold, and a
     * 64 MiB rewrite would sit group-readable for as long as it took.
     *
     * Through the handle rather than the pathname because the name would have to be
     * resolved a second time, and a staging name is exactly the kind of name a concurrent
     * writer can make mean something else. If there is no target, the temp keeps its fresh
     * default mode, the same as for write_file.
     */
    /*
     * One bit is held back until the end: OWNER-WRITE.
     *
     * A target that is read-only carries a mode we must not hand to the staging file while
     * we still own it. On Windows that mode is the READONLY attribute, and a read-only file
     * cannot be deleted - so a replacement that failed left its staging file behind, which
     * a native run found and no amount of reading the code here did. proven_fs_copy already
     * reasoned this way about its destination; this is the same reasoning one function over.
     *
     * Holding 0200 back costs nothing in confidentiality: owner-write is not a read
     * permission, and every bit that lets somebody else READ the payload is applied here,
     * before the payload exists.
     */
    proven_fs_perms_t staging_perms = (proven_fs_perms_t)(target.perms | 0200u);

    proven_err_t err = PROVEN_OK;
    if (have_target_perms) {
        err = internal_fchmod(f_res.value, staging_perms);
    }

    if (proven_is_ok(err)) {
        err = proven_fs_write_all(f_res.value, data);
    }

    /* The exact mode goes on once the payload is in, and still before the rename that
     * publishes it - so the file is never VISIBLE under the wrong mode. */
    if (proven_is_ok(err) && have_target_perms && staging_perms != target.perms) {
        err = internal_fchmod(f_res.value, target.perms);
    }

    if (proven_is_ok(err) && durable) {
        /* The data has to be on the disk BEFORE the rename makes it visible under
         * the target name. Rename first and sync after, and a power cut in between
         * leaves the name pointing at a file whose contents never arrived - which
         * is exactly the corruption an atomic write exists to prevent. */
        err = proven_fs_sync(f_res.value);
    }

    /* And the close can fail too, which means the temp does not hold what we think it
     * holds. Renaming it over the target would then publish content the filesystem
     * refused to write - the exact corruption an atomic write exists to prevent. */
    {
        proven_err_t cerr = proven_fs_close(f_res.value);
        if (proven_is_ok(err)) err = cerr;
    }

    if (proven_is_ok(err)) {
        /* The protected-target question was answered before anything was created. */
        err = internal_rename_raw(scratch, tmp_view, path);
    }

    if (proven_is_ok(err) && durable) {
        /* And the rename itself is only durable once the DIRECTORY has reached the
         * disk. Syncing the file alone leaves a window where the bytes are safe and
         * the name that points at them is not.
         *
         * Windows cannot flush a directory. Flushing the renamed file writes out NTFS's
         * journal, and the rename with it. The flush before the rename does not count: with
         * the kernel stopped right after 40 renames, all 40 were lost without this one and
         * none with it. */
        err = proven_fs_sync_dir(scratch, internal_parent_dir(path));
        if (err == PROVEN_ERR_UNSUPPORTED) {
            proven_result_file_t f = proven_fs_open(scratch, path, (proven_fs_mode_t)(PROVEN_FS_READ | PROVEN_FS_WRITE));
            err = f.err;
            if (proven_is_ok(err)) {
                err = proven_fs_sync(f.value);
                const proven_err_t cerr = proven_fs_close(f.value);
                if (proven_is_ok(err)) err = cerr;
            }
        }
    }

    if (!proven_is_ok(err)) {
        /*
         * Leave no debris behind; the remove itself cannot rescue the error.
         *
         * Make it removable first. By this point the staging file may be carrying the
         * target's exact mode, and on Windows a read-only file cannot be deleted at all -
         * so the cleanup silently failed and the debris stayed. Restoring owner-write is
         * the whole fix, and it is harmless: the file is about to stop existing.
         */
        (void)proven_fs_chmod(scratch, tmp_view, (proven_fs_perms_t)0600u);
        (void)proven_fs_remove(scratch, tmp_view);
    }

    scratch.free_fn(scratch.ctx, tmp);
    return err;
}

proven_err_t proven_fs_write_file_atomic(proven_allocator_t scratch, proven_u8str_view_t path, proven_mem_view_t data) {
    return internal_write_file_atomic(scratch, path, data, false);
}

proven_err_t proven_fs_write_file_durable(proven_allocator_t scratch, proven_u8str_view_t path, proven_mem_view_t data) {
    return internal_write_file_atomic(scratch, path, data, true);
}


// -------------------------------------------------------------
// Streaming directory iteration
// -------------------------------------------------------------

proven_result_dir_t proven_fs_dir_open(proven_allocator_t scratch, proven_u8str_view_t path) {
    proven_result_dir_t res = {0};
    proven_internal_result_cstr_t p_res = internal_view_to_cstr(scratch, path);
    if (!proven_is_ok(p_res.err)) {
        res.err = p_res.err;
        return res;
    }

    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_ERROR;
    proven_sys_dir_handle_t dh = proven_sys_fs_dir_open(p_res.value, &why);
    fsi_cstr_free(scratch, p_res.value);

    if (!dh.internal) {
        res.err = fsi_err(why);
        return res;
    }
    res.err = PROVEN_OK;
    res.value.internal = dh.internal;
    return res;
}

proven_err_t proven_fs_dir_next(proven_fs_dir_t *dir, proven_fs_dir_entry_t *out_entry) {
    if (!dir || !dir->internal || !out_entry) return PROVEN_ERR_INVALID_ARG;

    proven_sys_dir_entry_t se = {0};
    proven_sys_dir_handle_t dh = { .internal = dir->internal };
    int step = internal_dir_step_text(dh, &se);
    if (step == 0) return PROVEN_ERR_EOF;
    if (step < 0) return PROVEN_ERR_IO;   /* a failed read is not an empty directory */

    /* Borrowed: the name points into the iterator's own storage, which is what lets a
     * huge directory be walked without an allocation per entry. An entry whose name is not
     * valid text is reported with an empty name and PROVEN_ERR_INVALID_ENCODING; the next
     * call goes on with the next entry. */
    out_entry->name = step == 2 ? (proven_u8str_view_t){ .ptr = (const proven_u8 *)"", .size = 0 }
                                : proven_u8str_view_from_bytes(se.name, se.name_len);
    /* A symlink, FIFO, socket or device is neither. It used to be reported as a regular
     * file, which told the caller it could open it and read bytes out of it - and a
     * dangling symlink cannot even be opened. */
    out_entry->type = se.is_dir ? PROVEN_FS_TYPE_DIR
                    : se.is_regular ? PROVEN_FS_TYPE_FILE
                    : PROVEN_FS_TYPE_OTHER;
    out_entry->is_symlink = se.is_symlink;
    out_entry->size = se.size;
    out_entry->dev = se.dev;
    out_entry->ino = se.ino;
    return step == 2 ? PROVEN_ERR_INVALID_ENCODING : PROVEN_OK;
}

void proven_fs_dir_close(proven_fs_dir_t *dir) {
    if (!dir || !dir->internal) return;
    proven_sys_fs_dir_close((proven_sys_dir_handle_t){ .internal = dir->internal });
    dir->internal = (void *)0;
}

proven_err_t proven_fs_chmod(proven_allocator_t scratch, proven_u8str_view_t path, proven_fs_perms_t perms) {
    const proven_fs_perms_t supported_perms =
        PROVEN_FS_PERM_OWNER_R | PROVEN_FS_PERM_OWNER_W | PROVEN_FS_PERM_OWNER_X |
        PROVEN_FS_PERM_GROUP_R | PROVEN_FS_PERM_GROUP_W | PROVEN_FS_PERM_GROUP_X |
        PROVEN_FS_PERM_OTHER_R | PROVEN_FS_PERM_OTHER_W | PROVEN_FS_PERM_OTHER_X;
    if (((proven_fs_perms_t)perms & ~supported_perms) != 0) {
        return PROVEN_ERR_INVALID_ARG;
    }
    proven_internal_result_cstr_t p_res = internal_view_to_cstr(scratch, path);
    if (!proven_is_ok(p_res.err)) return p_res.err;

    proven_sys_fs_open_result_t why = proven_sys_fs_chmod_checked(p_res.value, (unsigned int)perms);
    fsi_cstr_free(scratch, p_res.value);
    return internal_err_from_refusal(why);
}

proven_err_t proven_fs_lock(proven_file_t file, proven_fs_lock_type_t type, bool wait) {
    int t = 0;
    if (type == PROVEN_FS_LOCK_SHARED) {
        t = 0;
    } else if (type == PROVEN_FS_LOCK_EXCLUSIVE) {
        t = 1;
    } else if (type == PROVEN_FS_LOCK_UNLOCK) {
        t = 2;
    } else {
        return PROVEN_ERR_INVALID_ARG;
    }

#if defined(_WIN32) || defined(_WIN64)
    proven_sys_file_handle_t h = { .handle = file.internal.ptr };
#else
    proven_sys_file_handle_t h = { .fd = file.internal.fd };
#endif
    return internal_err_from_refusal(proven_sys_fs_lock_checked(h, t, wait));
}

/*
 * The same lookup proven_fs_stat does, but it says which kind of "no" it got.
 *
 * A caller that is about to replace a file needs "there is nothing there" and "I could
 * not find out" apart: the first means there is no mode to carry across, the second means
 * it does not know what it is about to overwrite. The public proven_fs_stat keeps
 * collapsing both into PROVEN_ERR_IO, because that is what its callers already expect.
 */
static void internal_stat_from_sys(const proven_sys_fs_stat_t *se, proven_fs_stat_t *out_stat);

static proven_err_t internal_stat_impl(proven_allocator_t scratch, proven_u8str_view_t path,
                                       proven_fs_stat_t *out_stat, bool *out_missing) {
    if (!out_stat) return PROVEN_ERR_INVALID_ARG;

    proven_internal_result_cstr_t p_res = internal_view_to_cstr(scratch, path);
    if (!proven_is_ok(p_res.err)) return p_res.err;

    proven_sys_fs_stat_t se = {0};
    proven_sys_fs_stat_result_t kind = proven_sys_fs_stat_checked(p_res.value, &se);
    fsi_cstr_free(scratch, p_res.value);

    if (kind == PROVEN_SYS_FS_STAT_NOT_FOUND) {
        if (out_missing) { *out_missing = true; return PROVEN_OK; }
        return PROVEN_ERR_NOT_FOUND;   /* D-107: was PROVEN_ERR_IO, unlike proven_fs_stat_at */
    }
    if (kind != PROVEN_SYS_FS_STAT_OK) return PROVEN_ERR_IO;
    internal_stat_from_sys(&se, out_stat);
    return PROVEN_OK;
}

/* The platform's record as the public one: every stat form answers through here. */
static void internal_stat_from_sys(const proven_sys_fs_stat_t *sep, proven_fs_stat_t *out_stat) {
    const proven_sys_fs_stat_t se = *sep;
    out_stat->size = se.size;
    out_stat->type = se.is_dir ? PROVEN_FS_TYPE_DIR
                   : se.is_regular ? PROVEN_FS_TYPE_FILE
                   : PROVEN_FS_TYPE_OTHER;
    /* Permission bits only. se.mode is the raw st_mode, which also carries the
     * file-type bits (S_IFREG and friends). Handing those back in a field typed
     * proven_fs_perms_t broke the most obvious use of it: feeding a stat's perms
     * straight to proven_fs_chmod, which rejects any bit outside the nine it
     * supports and so returned PROVEN_ERR_INVALID_ARG for every real file.
     * The proven_fs_perms_t bits are laid out exactly as the POSIX low nine. */
    out_stat->perms = (proven_fs_perms_t)(se.mode & 0777u);
    out_stat->modified_at = se.mtime;
    out_stat->modified_ns = se.mtime_ns;
    out_stat->created_at = 0; // standard stat doesn't provide birth time on all posix
    out_stat->dev = se.dev;
    out_stat->ino = se.ino;
    out_stat->uid = se.uid;
    out_stat->gid = se.gid;
    out_stat->accessed_at = se.atime;
    out_stat->accessed_ns = se.atime_ns;
    out_stat->changed_at = se.ctime;
    out_stat->changed_ns = se.ctime_ns;
    out_stat->links = se.nlink;
    out_stat->is_link = se.is_link;
    out_stat->attrs = se.attrs;
    out_stat->attrs_supported = se.attrs_supported;
}

proven_err_t proven_fs_stat(proven_allocator_t scratch, proven_u8str_view_t path, proven_fs_stat_t *out_stat) {
    return internal_stat_impl(scratch, path, out_stat, NULL);
}

proven_err_t proven_fs_symlink(proven_allocator_t scratch, proven_u8str_view_t target, proven_u8str_view_t linkpath) {
    proven_internal_result_cstr_t t_res = internal_view_to_cstr(scratch, target);
    if (!proven_is_ok(t_res.err)) return t_res.err;

    proven_internal_result_cstr_t l_res = internal_view_to_cstr(scratch, linkpath);
    if (!proven_is_ok(l_res.err)) {
        fsi_cstr_free(scratch, t_res.value);
        return l_res.err;
    }

    proven_sys_fs_open_result_t why = proven_sys_fs_symlink_checked(t_res.value, l_res.value);
    fsi_cstr_free(scratch, t_res.value);
    fsi_cstr_free(scratch, l_res.value);
    switch (why) {
        case PROVEN_SYS_FS_OPEN_OK:        return PROVEN_OK;
        case PROVEN_SYS_FS_OPEN_NOT_FOUND: return PROVEN_ERR_NOT_FOUND;   /* the link's directory */
        case PROVEN_SYS_FS_OPEN_DENIED:    return PROVEN_ERR_PERMISSION;  /* Windows: no Developer Mode or privilege */
        default:                           return PROVEN_ERR_IO;
    }
}

proven_err_t proven_fs_link(proven_allocator_t scratch, proven_u8str_view_t oldpath, proven_u8str_view_t newpath) {
    proven_internal_result_cstr_t o_res = internal_view_to_cstr(scratch, oldpath);
    if (!proven_is_ok(o_res.err)) return o_res.err;

    proven_internal_result_cstr_t n_res = internal_view_to_cstr(scratch, newpath);
    if (!proven_is_ok(n_res.err)) {
        fsi_cstr_free(scratch, o_res.value);
        return n_res.err;
    }

    proven_sys_fs_open_result_t why = proven_sys_fs_link_checked(o_res.value, n_res.value);
    fsi_cstr_free(scratch, o_res.value);
    fsi_cstr_free(scratch, n_res.value);
    return internal_err_from_refusal(why);
}

bool proven_fs_is_absolute(proven_u8str_view_t path) {
    if (path.size == 0 || !path.ptr) return false;
#define PROVEN_FS_IS_SEP(c) ((c) == '/' || (c) == '\\')
    // POSIX root
    if (path.ptr[0] == '/') return true;
    // Windows UNC, device, and extended prefixes.
    if (path.size >= 2 && PROVEN_FS_IS_SEP(path.ptr[0]) && PROVEN_FS_IS_SEP(path.ptr[1])) return true;
    // Windows drive root (e.g., C:/)
    if (path.size >= 3 &&
        ((path.ptr[0] >= 'a' && path.ptr[0] <= 'z') || (path.ptr[0] >= 'A' && path.ptr[0] <= 'Z')) &&
        path.ptr[1] == ':' &&
        PROVEN_FS_IS_SEP(path.ptr[2])) {
        return true;
    }
#undef PROVEN_FS_IS_SEP
    return false;
}

// -------------------------------------------------------------
// Recursive walk
//
// Written to the contract in include/proven/fs.h, whose test (tests/test_unit_fs_walk)
// landed red one commit earlier. Nothing that test asserts was changed to make this pass.
// -------------------------------------------------------------

typedef struct {
    proven_fs_dir_t     dir;
    proven_size_t       path_len;   /* length of `path` when this level was entered */
    unsigned long long  dev;
    unsigned long long  ino;
} proven_fs_walk_frame_t;

typedef struct {
    proven_allocator_t     alloc;
    proven_size_t          max_depth;

    /* ONE path buffer, reused and only ever grown: the walk costs no allocation per entry,
     * which is what makes its memory a function of DEPTH rather than of breadth. */
    proven_byte_t         *path;
    proven_size_t          path_len;
    proven_size_t          path_cap;
    proven_fs_walk_frame_t stack[PROVEN_FS_WALK_DEPTH_LIMIT];
    proven_size_t          depth;   /* number of open frames */

    /*
     * The path buffer currently holds the entry we handed to the caller last time - their
     * `path` view points into it, and it must stay valid until they ask for the next one.
     * So the work of moving on happens at the START of the next call:
     *
     *   pending_descend: that entry was a directory we are going to enter.
     *   pending_trim:    that entry was not, and the path goes back to its parent.
     *
     * `pending_path_len` is the parent's length in both cases.
     */
    const char            *pending_name;  /* PAL storage until the next step on the parent. */
    bool                   pending_descend;
    bool                   pending_trim;
    proven_size_t          pending_path_len;
} proven_fs_walk_state_t;

static proven_u8str_view_t walk_path(const proven_fs_walk_state_t *s) {
    return (proven_u8str_view_t){ .ptr = s->path, .size = s->path_len };
}

static proven_err_t walk_reserve(proven_fs_walk_state_t *s, proven_size_t need) {
    if (need <= s->path_cap) return PROVEN_OK;

    proven_size_t cap = s->path_cap ? s->path_cap : 128u;
    while (cap < need) {
        if (PROVEN_CKD_MUL(&cap, cap, 2u)) return PROVEN_ERR_OVERFLOW;
    }

    proven_result_mem_mut_t m = s->alloc.realloc_fn(s->alloc.ctx, s->path, s->path_cap, cap, 1u);
    if (!proven_is_ok(m.err)) return m.err;   /* realloc is failure-atomic: the old block lives */

    s->path = (proven_byte_t *)m.value.ptr;
    s->path_cap = cap;
    return PROVEN_OK;
}

/* Append "/name". */
static proven_err_t walk_push_name(proven_fs_walk_state_t *s, proven_u8str_view_t name) {
    proven_size_t need;
    if (PROVEN_CKD_ADD(&need, s->path_len, name.size) || PROVEN_CKD_ADD(&need, need, 1u)) {
        return PROVEN_ERR_OVERFLOW;   /* '/' */
    }
    const bool ends_in_sep = s->path_len > 0 && internal_is_separator(s->path[s->path_len - 1]);   /* the root "/" */
    proven_err_t e = walk_reserve(s, need);
    if (!proven_is_ok(e)) return e;

    if (!ends_in_sep) s->path[s->path_len++] = (proven_byte_t)'/';
    for (proven_size_t i = 0; i < name.size; ++i) s->path[s->path_len + i] = name.ptr[i];
    s->path_len += name.size;
    return PROVEN_OK;
}

static void walk_truncate(proven_fs_walk_state_t *s, proven_size_t len) {
    if (len <= s->path_len) {
        s->path_len = len;
    }
}

/* Is (dev, ino) already an ancestor on the current path? That is a cycle, and it is the
 * only thing standing between this walk and an infinite loop through `loop -> ..`. */
static bool walk_is_ancestor(const proven_fs_walk_state_t *s, unsigned long long dev, unsigned long long ino) {
    for (proven_size_t i = 0; i < s->depth; ++i) {
        if (s->stack[i].dev == dev && s->stack[i].ino == ino) return true;
    }
    return false;
}

proven_result_walk_t proven_fs_walk_open(proven_allocator_t alloc, proven_u8str_view_t root,
                                         proven_size_t max_depth) {
    proven_result_walk_t res = {0};

    if (!proven_alloc_is_valid(alloc) || root.size == 0 || !root.ptr) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }

    proven_result_mem_mut_t mem = alloc.alloc_fn(alloc.ctx, sizeof(proven_fs_walk_state_t),
                                                 alignof(proven_fs_walk_state_t));
    if (!proven_is_ok(mem.err)) {
        res.err = mem.err;
        return res;
    }

    proven_fs_walk_state_t *s = (proven_fs_walk_state_t *)mem.value.ptr;
    for (proven_size_t i = 0; i < sizeof *s; ++i) ((proven_byte_t *)s)[i] = 0;
    s->alloc = alloc;
    s->max_depth = max_depth;

    proven_err_t perr = walk_reserve(s, root.size);
    if (!proven_is_ok(perr)) {
        alloc.free_fn(alloc.ctx, s);
        res.err = perr;
        return res;
    }
    for (proven_size_t i = 0; i < root.size; ++i) s->path[i] = root.ptr[i];
    s->path_len = root.size;

    proven_result_dir_t d = proven_fs_dir_open(alloc, root);
    if (!proven_is_ok(d.err)) {
        alloc.free_fn(alloc.ctx, s->path);
        alloc.free_fn(alloc.ctx, s);
        res.err = d.err;
        return res;
    }

    proven_fs_stat_t st = {0};
    (void)proven_fs_stat(alloc, root, &st);   /* dev/ino of the root: the first ancestor */

    s->stack[0].dir = d.value;
    s->stack[0].path_len = s->path_len;
    s->stack[0].dev = st.dev;
    s->stack[0].ino = st.ino;
    s->depth = 1;

    res.err = PROVEN_OK;
    res.value.internal = s;
    return res;
}

proven_err_t proven_fs_walk_next(proven_fs_walk_t *walk, proven_fs_walk_entry_t *out_entry) {
    if (!walk || !walk->internal || !out_entry) return PROVEN_ERR_INVALID_ARG;
    proven_fs_walk_state_t *s = (proven_fs_walk_state_t *)walk->internal;

    for (;;) {
        if (s->pending_trim) {
            /* The caller is done with the entry we handed them last time. */
            s->pending_trim = false;
            walk_truncate(s, s->pending_path_len);
        }

        /* A directory reported on the previous call is entered now - after the caller has
         * seen it, which is what pre-order means. */
        if (s->pending_descend) {
            s->pending_descend = false;

            proven_u8str_view_t dpath = walk_path(s);

            if (s->depth >= PROVEN_FS_WALK_DEPTH_LIMIT) {
                /*
                 * Deeper than the walk's own stack can hold. This IS an error, and saying so
                 * is the whole point: the first version just stopped descending, so a tree
                 * 300 levels deep came back with 256 entries and a clean PROVEN_ERR_EOF -
                 * the walk had hidden a subtree and reported success, which is precisely the
                 * failure this API's contract condemns. It does not get to commit it.
                 */
                out_entry->path = dpath;
                out_entry->name = dpath;
                for (proven_size_t i = dpath.size; i > 0; --i) {
                    if (dpath.ptr[i - 1] == (proven_u8)'/') {
                        out_entry->name.ptr = dpath.ptr + i;
                        out_entry->name.size = dpath.size - i;
                        break;
                    }
                }
                out_entry->type = PROVEN_FS_TYPE_DIR;
                out_entry->size = 0;
                out_entry->depth = s->depth - 1;
                out_entry->is_symlink = false;

                s->pending_trim = true;
                return PROVEN_ERR_OUT_OF_BOUNDS;
            }

            /*
             * Open the child RELATIVE TO the parent's open handle, refusing to follow a
             * symlink - not by re-opening the reconstructed path string.
             *
             * That string could be swapped out from under us: an entry that was a real
             * directory when it was listed can be a symlink-to-outside by the time we go to
             * enter it, and opening it by path would follow the link and walk the whole
             * filesystem. The audit's TOCTOU repro did exactly that. openat(parent, name,
             * O_NOFOLLOW) cannot be fooled that way - if `name` is a symlink now, the open
             * fails - and it is what makes "cannot escape" true rather than merely likely.
             *
             * We also take dev/ino from the handle we actually opened (fstat), not from a
             * path, so the cycle guard is checking the real directory too.
             */
            proven_fs_dir_t child = {0};
            unsigned long long cdev = 0, cino = 0;
            bool have_ids = false;
            proven_err_t open_err;

            if (proven_sys_fs_dir_supports_open_at()) {
                /* No step on the parent since its PAL name was borrowed. */
                proven_sys_dir_handle_t parent = { .internal = s->stack[s->depth - 1].dir.internal };
                proven_sys_dir_handle_t ch = proven_sys_fs_dir_open_at(parent, s->pending_name);
                if (ch.internal) {
                    child.internal = ch.internal;
                    have_ids = proven_sys_fs_dir_ids(ch, &cdev, &cino);
                    open_err = PROVEN_OK;
                } else {
                    open_err = PROVEN_ERR_IO;
                }
            } else {
                /* No fd-relative open on this platform: fall back to the by-path open, and
                 * stat the path for the cycle guard's ids - the one place that stat is worth
                 * paying for, rather than on every descent as it used to be. */
                proven_result_dir_t d = proven_fs_dir_open(s->alloc, dpath);
                child = d.value;
                open_err = d.err;
                if (proven_is_ok(open_err)) {
                    proven_fs_stat_t st = {0};
                    have_ids = proven_is_ok(proven_fs_stat(s->alloc, dpath, &st));
                    cdev = st.dev;
                    cino = st.ino;
                }
            }

            /* Re-check the cycle against what we actually opened. On a bind mount or a
             * hardlinked directory the openat succeeds and only the (dev, ino) tells us it
             * is an ancestor. */
            if (proven_is_ok(open_err) && have_ids && walk_is_ancestor(s, cdev, cino)) {
                proven_fs_dir_close(&child);
                walk_truncate(s, s->pending_path_len);
                continue;
            }

            if (!proven_is_ok(open_err)) {
                /* A directory we cannot read, or one that turned into a symlink under us.
                 * REPORT it - a subtree that silently vanishes is how a backup misses files
                 * and says it succeeded - and carry on with the next sibling. */
                out_entry->path = dpath;
                out_entry->name = dpath;   /* narrowed below */
                for (proven_size_t i = dpath.size; i > 0; --i) {
                    if (dpath.ptr[i - 1] == (proven_u8)'/') {
                        out_entry->name.ptr = dpath.ptr + i;
                        out_entry->name.size = dpath.size - i;
                        break;
                    }
                }
                out_entry->type = PROVEN_FS_TYPE_DIR;
                out_entry->size = 0;
                out_entry->depth = s->depth - 1;
                out_entry->is_symlink = false;

                /* Preserve the returned path until the next step. */
                s->pending_trim = true;
                return open_err;
            }

            s->stack[s->depth].dir = child;
            s->stack[s->depth].path_len = s->pending_path_len;
            s->stack[s->depth].dev = cdev;
            s->stack[s->depth].ino = cino;
            s->depth++;
            continue;
        }

        if (s->depth == 0) return PROVEN_ERR_EOF;

        proven_fs_walk_frame_t *top = &s->stack[s->depth - 1];
        proven_fs_dir_entry_t de = {0};
        proven_err_t e = proven_fs_dir_next(&top->dir, &de);

        if (e == PROVEN_ERR_EOF) {
            proven_fs_dir_close(&top->dir);
            walk_truncate(s, top->path_len);
            s->depth--;
            continue;
        }
        if (e == PROVEN_ERR_INVALID_ENCODING) {
            /* An entry whose name is not valid text (RFC-0009 D-003). Report it - with the
             * directory it is in as `path` and an empty `name`, since it has no name the
             * library can give - and keep reading this directory: the read itself did not
             * fail. Not descended into, whatever it is. */
            out_entry->path = walk_path(s);
            out_entry->name = de.name;
            out_entry->type = de.type;
            out_entry->size = de.size;
            out_entry->depth = s->depth - 1;
            out_entry->is_symlink = de.is_symlink;
            return e;
        }
        if (!proven_is_ok(e)) {
            /*
             * The directory's own read failed mid-iteration. Report it, name it, move on -
             * and describe it the SAME way the other two error branches do, which this one
             * used not to. `name` is the last component, not the whole path; and the depth
             * is the directory's OWN depth (the one it was reported at as an entry), not its
             * children's. We are inside the frame here, so that is s->depth - 2, where the
             * open-failure branch - which is one level shallower, before the frame is pushed
             * - correctly uses s->depth - 1.
             */
            proven_u8str_view_t dpath = walk_path(s);
            out_entry->path = dpath;
            out_entry->name = dpath;
            for (proven_size_t i = dpath.size; i > 0; --i) {
                if (dpath.ptr[i - 1] == (proven_u8)'/') {
                    out_entry->name.ptr = dpath.ptr + i;
                    out_entry->name.size = dpath.size - i;
                    break;
                }
            }
            out_entry->type = PROVEN_FS_TYPE_DIR;
            out_entry->size = 0;
            out_entry->depth = (s->depth >= 2) ? s->depth - 2 : 0;
            out_entry->is_symlink = false;

            proven_fs_dir_close(&top->dir);
            s->pending_trim = true;
            s->pending_path_len = top->path_len;
            s->depth--;
            return e;
        }

        proven_size_t base_len = s->path_len;
        proven_err_t perr = walk_push_name(s, de.name);
        if (!proven_is_ok(perr)) {
            walk_truncate(s, base_len);
            return perr;
        }

        proven_u8str_view_t full = walk_path(s);
        proven_size_t depth = s->depth - 1;

        out_entry->path = full;
        out_entry->name.ptr = full.ptr + base_len + 1u;
        out_entry->name.size = full.size - base_len - 1u;
        out_entry->type = de.type;
        out_entry->size = de.size;
        out_entry->depth = depth;
        out_entry->is_symlink = de.is_symlink;

        s->pending_path_len = base_len;
        if (de.type == PROVEN_FS_TYPE_DIR && !de.is_symlink &&
            (s->max_depth == PROVEN_FS_WALK_UNLIMITED || depth < s->max_depth)) {
            /* Report it now, enter it next time: that is what pre-order means. */
            s->pending_name = (const char *)de.name.ptr;  /* From proven_fs_dir_next above. */
            s->pending_descend = true;
            s->pending_trim = false;
        } else {
            /* A directory AT the limit is still reported - it is an entry - it is simply
             * not entered. Same for a file. Either way the path goes back to the parent's
             * at the start of the next call, not now: the caller is holding a view into it. */
            s->pending_descend = false;
            s->pending_trim = true;
        }
        return PROVEN_OK;
    }
}

void proven_fs_walk_close(proven_fs_walk_t *walk) {
    if (!walk || !walk->internal) return;
    proven_fs_walk_state_t *s = (proven_fs_walk_state_t *)walk->internal;

    for (proven_size_t i = 0; i < s->depth; ++i) {
        proven_fs_dir_close(&s->stack[i].dir);
    }
    proven_allocator_t a = s->alloc;
    if (s->path) a.free_fn(a.ctx, s->path);
    a.free_fn(a.ctx, s);
    walk->internal = NULL;
}

// -------------------------------------------------------------
// Temporary files and directories (RFC-0062)
// -------------------------------------------------------------

static bool internal_temp_prefix_ok(proven_u8str_view_t prefix) {
    if (prefix.size > INTERNAL_NAME_MAX - INTERNAL_TMP_RAND_LEN) return false;
    for (proven_size_t i = 0; i < prefix.size; ++i) {
        const proven_byte_t c = prefix.ptr[i];
        if (c == 0 || internal_is_separator(c)) return false;
#if defined(_WIN32) || defined(_WIN64)
        /* Not a name there; a colon would name a stream of another file. */
        if (c < 32 || c == '<' || c == '>' || c == ':' || c == '"' || c == '|' || c == '?' || c == '*') return false;
#endif
    }
    return true;
}

/* dir, a separator, prefix, and room for the random characters (zeros until internal_temp_name). */
static proven_err_t internal_temp_path(proven_allocator_t alloc, proven_u8str_view_t dir, proven_u8str_view_t prefix, proven_u8str_t *path) {
    if (!proven_alloc_is_valid(alloc) || !dir.ptr || dir.size == 0 || view_has_nul(dir) || (prefix.size > 0 && !prefix.ptr)) return PROVEN_ERR_INVALID_ARG;
    if (!internal_temp_prefix_ok(prefix)) return PROVEN_ERR_INVALID_ARG;
    const bool sep = !internal_is_separator(dir.ptr[dir.size - 1]);
    proven_size_t n;
    if (PROVEN_CKD_ADD(&n, dir.size, prefix.size + INTERNAL_TMP_RAND_LEN + (sep ? 1u : 0u))) return PROVEN_ERR_OVERFLOW;
    proven_result_u8str_t r = proven_u8str_create(alloc, n);
    if (!proven_is_ok(r.err)) return r.err;
    static const proven_byte_t slash = (proven_byte_t)PROVEN_FS_PATH_SEP;
    static const proven_byte_t zeros[INTERNAL_TMP_RAND_LEN] = { '0', '0', '0', '0', '0', '0', '0', '0', '0', '0', '0', '0', '0' };
    proven_err_t e = proven_u8str_append(&r.value, dir);
    if (proven_is_ok(e) && sep) e = proven_u8str_append(&r.value, (proven_u8str_view_t){ .ptr = &slash, .size = 1 });
    if (proven_is_ok(e)) e = proven_u8str_append(&r.value, prefix);
    if (proven_is_ok(e)) e = proven_u8str_append(&r.value, (proven_u8str_view_t){ .ptr = zeros, .size = sizeof zeros });
    /* A name a cleanup of the library's own leftovers would take for one. */
    if (proven_is_ok(e) && proven_fs_is_staging_name(proven_u8str_as_view(&r.value))) e = PROVEN_ERR_INVALID_ARG;
    if (!proven_is_ok(e)) { proven_u8str_destroy(alloc, &r.value); return e; }
    *path = r.value;
    return PROVEN_OK;
}

static void internal_temp_name(proven_u8str_t *path) {
    proven_byte_t *s = path->internal.ptr + path->internal.len - INTERNAL_TMP_RAND_LEN;
    proven_u64 bits = internal_tmp_bits(s);
    for (proven_size_t i = 0; i < INTERNAL_TMP_RAND_LEN; ++i, bits >>= 5) s[i] = (proven_byte_t)internal_tmp_alphabet[bits & 31u];
}

proven_result_fs_temp_t proven_fs_temp_create(proven_allocator_t alloc, proven_u8str_view_t dir, proven_u8str_view_t prefix) {
    proven_result_fs_temp_t r = { 0 };
    r.err = internal_temp_path(alloc, dir, prefix, &r.value.path);
    if (!proven_is_ok(r.err)) return r;
    proven_result_file_t f = { .err = PROVEN_ERR_EXISTS };
    /* As a staging name: only a name that is taken is worth another. */
    for (int attempt = 0; attempt < INTERNAL_TMP_ATTEMPTS && f.err == PROVEN_ERR_EXISTS; ++attempt) {
        internal_temp_name(&r.value.path);
        f = internal_fs_open_with(alloc, proven_u8str_as_view(&r.value.path), (proven_fs_mode_t)(PROVEN_FS_READ | PROVEN_FS_WRITE | PROVEN_FS_CREATE_NEW), PROVEN_SYS_FS_PRIVATE);
    }
    if (!proven_is_ok(f.err)) {
        proven_u8str_destroy(alloc, &r.value.path);
        return (proven_result_fs_temp_t){ .err = f.err };
    }
    r.value.file = f.value;
    r.value.open = true;
    return r;
}

proven_result_file_t proven_fs_temp_unnamed(proven_allocator_t scratch, proven_u8str_view_t dir) {
    proven_u8str_t path = { 0 };
    proven_result_file_t r = { .err = internal_temp_path(scratch, dir, (proven_u8str_view_t){ 0 }, &path) };
    if (!proven_is_ok(r.err)) return r;
    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_ERROR;
    bool unknown = true;
    proven_internal_result_cstr_t c = internal_view_to_cstr(scratch, dir);
    proven_sys_file_handle_t h = { 0 };
    if (proven_is_ok(c.err)) {
        h = proven_sys_fs_open_nameless(c.value, &why, &unknown);
        fsi_cstr_free(scratch, c.value);
    }
    if (proven_is_ok(c.err) && unknown) {
        why = PROVEN_SYS_FS_OPEN_EXISTS;
        for (int attempt = 0; attempt < INTERNAL_TMP_ATTEMPTS && why == PROVEN_SYS_FS_OPEN_EXISTS; ++attempt) {
            internal_temp_name(&path);
            c = internal_view_to_cstr(scratch, proven_u8str_as_view(&path));
            if (!proven_is_ok(c.err)) break;
            h = proven_sys_fs_open_vanishing(c.value, &why);
            fsi_cstr_free(scratch, c.value);
        }
    }
    proven_u8str_destroy(scratch, &path);
    if (!proven_is_ok(c.err)) { r.err = c.err; return r; }
    r.err = internal_err_from_refusal(why);
    if (!proven_is_ok(r.err)) return r;
#if defined(_WIN32) || defined(_WIN64)
    r.value.internal.ptr = h.handle;
#else
    r.value.internal.fd = h.fd;
#endif
    return r;
}

proven_err_t proven_fs_temp_discard(proven_allocator_t alloc, proven_fs_temp_t *temp) {
    if (!temp) return PROVEN_ERR_INVALID_ARG;
    proven_err_t e = PROVEN_OK;
    if (temp->open) e = proven_fs_close(temp->file);
    const proven_u8str_view_t path = proven_u8str_as_view(&temp->path);
    if (path.size > 0) {
        const proven_err_t r = proven_fs_remove(alloc, path);
        if (proven_is_ok(e)) e = r;
        proven_u8str_destroy(alloc, &temp->path);
    }
    *temp = (proven_fs_temp_t){ 0 };
    return e;
}

proven_err_t proven_fs_temp_keep(proven_fs_temp_t *temp) {
    if (!temp) return PROVEN_ERR_INVALID_ARG;
    if (!temp->open) return PROVEN_ERR_INVALID_STATE;
    temp->open = false;
    return proven_fs_close(temp->file);
}

void proven_fs_temp_forget(proven_allocator_t alloc, proven_fs_temp_t *temp) {
    if (!temp) return;
    if (temp->open) (void)proven_fs_close(temp->file);
    if (proven_u8str_as_view(&temp->path).size > 0) proven_u8str_destroy(alloc, &temp->path);
    *temp = (proven_fs_temp_t){ 0 };
}

proven_result_u8str_t proven_fs_temp_dir_create(proven_allocator_t alloc, proven_u8str_view_t dir, proven_u8str_view_t prefix) {
    proven_result_u8str_t r = { 0 };
    r.err = internal_temp_path(alloc, dir, prefix, &r.value);
    if (!proven_is_ok(r.err)) return r;
    r.err = PROVEN_ERR_EXISTS;
    for (int attempt = 0; attempt < INTERNAL_TMP_ATTEMPTS && r.err == PROVEN_ERR_EXISTS; ++attempt) {
        internal_temp_name(&r.value);
        proven_internal_result_cstr_t c = internal_view_to_cstr(alloc, proven_u8str_as_view(&r.value));
        r.err = c.err;
        if (!proven_is_ok(c.err)) break;
        r.err = internal_err_from_refusal(proven_sys_fs_mkdir_private(c.value));
        fsi_cstr_free(alloc, c.value);
    }
    if (!proven_is_ok(r.err)) {
        proven_u8str_destroy(alloc, &r.value);
        r.value = (proven_u8str_t){ 0 };
    }
    return r;
}

proven_result_u8str_t proven_fs_temp_dir(proven_allocator_t alloc) {
    proven_result_u8str_t r = { 0 };
    if (!proven_alloc_is_valid(alloc)) { r.err = PROVEN_ERR_INVALID_ARG; return r; }
    char buf[4096];
    size_t n = 0;
    if (!proven_sys_fs_temp_dir(buf, sizeof buf, &n)) { r.err = PROVEN_ERR_OUT_OF_BOUNDS; return r; }
    const proven_u8str_view_t v = { .ptr = (const proven_byte_t *)buf, .size = n };
    if (proven_utf8_validate(v, (proven_size_t *)0) != PROVEN_OK) { r.err = PROVEN_ERR_INVALID_ENCODING; return r; }
    return proven_u8str_create_from_view(alloc, v);
}

// -------------------------------------------------------------
// A directory handle, and one name at a time under it (RFC-0070 P1)
// -------------------------------------------------------------

/* One name, checked by THE NAME RULE (fs.h) and copied to `buf` with its NUL. */
static proven_err_t internal_name(proven_u8str_view_t name, char buf[PROVEN_FS_NAME_MAX + 1]) {
    if (name.size == 0 || !name.ptr) return PROVEN_ERR_INVALID_ARG;
    if (name.size > PROVEN_FS_NAME_MAX) return PROVEN_ERR_OUT_OF_BOUNDS;
    if ((name.size == 1 && name.ptr[0] == '.') || (name.size == 2 && name.ptr[0] == '.' && name.ptr[1] == '.'))
        return PROVEN_ERR_INVALID_ARG;
    for (proven_size_t i = 0; i < name.size; ++i) {
        const proven_u8 c = name.ptr[i];
        if (c == 0 || c == '/') return PROVEN_ERR_INVALID_ARG;
#if defined(_WIN32) || defined(_WIN64)
        if (c < 0x20 || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
            return PROVEN_ERR_INVALID_ARG;
#endif
    }
    if (proven_utf8_to_utf16_size(name).err != PROVEN_OK) return PROVEN_ERR_INVALID_ENCODING;
#if defined(_WIN32) || defined(_WIN64)
    const proven_u8 last = name.ptr[name.size - 1];
    if (last == '.' || last == ' ') return PROVEN_ERR_INVALID_ARG;
    if (proven_internal_path_dos_reserved(name)) return PROVEN_ERR_INVALID_ARG;
#endif
    for (proven_size_t i = 0; i < name.size; ++i) buf[i] = (char)name.ptr[i];
    buf[name.size] = '\0';
    return PROVEN_OK;
}

proven_result_dirh_t proven_fs_dirh_open(proven_allocator_t scratch, proven_u8str_view_t path) {
    proven_result_dirh_t res = {0};
    proven_internal_result_cstr_t p = internal_view_to_cstr(scratch, path);
    if (!proven_is_ok(p.err)) { res.err = p.err; return res; }
    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_ERROR;
    proven_sys_dirh_t h = proven_sys_fs_dirh_open(p.value, &why);
    fsi_cstr_free(scratch, p.value);
    if (!proven_sys_fs_dirh_valid(h)) { res.err = fsi_err(why); return res; }
    res.value = fsi_dirh(h);
    return res;
}

proven_result_dirh_t proven_fs_dirh_open_at(proven_fs_dirh_t dir, proven_u8str_view_t name) {
    proven_result_dirh_t res = {0};
    char nb[PROVEN_FS_NAME_MAX + 1];
    if (!FSI_DIRH_OK(dir)) { res.err = PROVEN_ERR_INVALID_ARG; return res; }
    res.err = internal_name(name, nb);
    if (!proven_is_ok(res.err)) return res;
    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_ERROR;
    proven_sys_dirh_t h = proven_sys_fs_dirh_open_at(FSI_DIRH_SYS(dir), nb, &why);
    if (!proven_sys_fs_dirh_valid(h)) { res.err = fsi_err(why); return res; }
    res.value = fsi_dirh(h);
    return res;
}

void proven_fs_dirh_close(proven_fs_dirh_t dir) {
    if (FSI_DIRH_OK(dir)) proven_sys_fs_dirh_close(FSI_DIRH_SYS(dir));
}

proven_result_file_t proven_fs_open_at(proven_fs_dirh_t dir, proven_u8str_view_t name, proven_fs_mode_t mode) {
    proven_result_file_t res = {0};
    char nb[PROVEN_FS_NAME_MAX + 1];
    if (!FSI_DIRH_OK(dir)) { res.err = PROVEN_ERR_INVALID_ARG; return res; }
    int flags = (int)mode;
    const int supported = PROVEN_FS_READ | PROVEN_FS_WRITE | PROVEN_FS_APPEND | PROVEN_FS_CREATE | PROVEN_FS_TRUNC | PROVEN_FS_CREATE_NEW | PROVEN_FS_OWNER_ONLY;
    /* The same mode rules as proven_fs_open. */
    if ((flags & ~supported) || ((flags & PROVEN_FS_APPEND) && (flags & PROVEN_FS_TRUNC)) ||
        ((flags & PROVEN_FS_TRUNC) && !(flags & (PROVEN_FS_WRITE | PROVEN_FS_APPEND))) ||
        ((flags & PROVEN_FS_OWNER_ONLY) && !(flags & (PROVEN_FS_CREATE | PROVEN_FS_CREATE_NEW)))) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    if (!(flags & (PROVEN_FS_READ | PROVEN_FS_WRITE | PROVEN_FS_APPEND))) flags |= PROVEN_FS_READ;
    flags = internal_owner_only_flag(flags);
    res.err = internal_name(name, nb);
    if (!proven_is_ok(res.err)) return res;
    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_ERROR;
    proven_sys_file_handle_t h = proven_sys_fs_open_at(FSI_DIRH_SYS(dir), nb, flags, &why);
    if (why != PROVEN_SYS_FS_OPEN_OK) { res.err = fsi_err(why); return res; }
#if defined(_WIN32) || defined(_WIN64)
    res.value.internal.ptr = h.handle;
#else
    res.value.internal.fd = h.fd;
#endif
    return res;
}

proven_err_t proven_fs_mkdir_at(proven_fs_dirh_t dir, proven_u8str_view_t name) {
    char nb[PROVEN_FS_NAME_MAX + 1];
    if (!FSI_DIRH_OK(dir)) return PROVEN_ERR_INVALID_ARG;
    proven_err_t err = internal_name(name, nb);
    if (!proven_is_ok(err)) return err;
    return fsi_err(proven_sys_fs_mkdir_at(FSI_DIRH_SYS(dir), nb, false));
}

/* ---- Owner-only files and directories (RFC-0070 P2) ---- */

proven_err_t proven_fs_mkdir_owner_only(proven_allocator_t scratch, proven_u8str_view_t path) {
    proven_internal_result_cstr_t p = internal_view_to_cstr(scratch, path);
    if (!proven_is_ok(p.err)) return p.err;
    proven_sys_fs_open_result_t why = proven_sys_fs_mkdir_owner_only(p.value);
    fsi_cstr_free(scratch, p.value);
    return internal_err_from_refusal(why);
}

proven_err_t proven_fs_mkdir_owner_only_at(proven_fs_dirh_t dir, proven_u8str_view_t name) {
    char nb[PROVEN_FS_NAME_MAX + 1];
    if (!FSI_DIRH_OK(dir)) return PROVEN_ERR_INVALID_ARG;
    proven_err_t err = internal_name(name, nb);
    if (!proven_is_ok(err)) return err;
    return fsi_err(proven_sys_fs_mkdir_at(FSI_DIRH_SYS(dir), nb, true));
}

proven_err_t proven_fs_make_owner_only(proven_allocator_t scratch, proven_u8str_view_t path) {
    proven_internal_result_cstr_t p = internal_view_to_cstr(scratch, path);
    if (!proven_is_ok(p.err)) return p.err;
    proven_sys_fs_open_result_t why = proven_sys_fs_make_owner_only(p.value);
    fsi_cstr_free(scratch, p.value);
    return internal_err_from_refusal(why);
}

proven_err_t proven_fs_is_owner_only(proven_file_t file, bool *out) {
    if (!out) return PROVEN_ERR_INVALID_ARG;
    *out = false;
#if defined(_WIN32) || defined(_WIN64)
    if (!file.internal.ptr) return PROVEN_ERR_INVALID_ARG;
    proven_sys_file_handle_t h = { .handle = file.internal.ptr };
#else
    if (file.internal.fd < 0) return PROVEN_ERR_INVALID_ARG;
    proven_sys_file_handle_t h = { .fd = file.internal.fd };
#endif
    return internal_err_from_refusal(proven_sys_fs_is_owner_only(h, out));
}

proven_err_t proven_fs_path_is_owner_only(proven_allocator_t scratch, proven_u8str_view_t path, bool *out) {
    if (!out) return PROVEN_ERR_INVALID_ARG;
    *out = false;
    proven_internal_result_cstr_t p = internal_view_to_cstr(scratch, path);
    if (!proven_is_ok(p.err)) return p.err;
    proven_sys_fs_open_result_t why = proven_sys_fs_path_is_owner_only(p.value, out);
    fsi_cstr_free(scratch, p.value);
    return internal_err_from_refusal(why);
}

proven_err_t proven_fs_remove_at(proven_fs_dirh_t dir, proven_u8str_view_t name, proven_fs_type_t kind) {
    char nb[PROVEN_FS_NAME_MAX + 1];
    if (!FSI_DIRH_OK(dir) || (kind != PROVEN_FS_TYPE_FILE && kind != PROVEN_FS_TYPE_DIR)) return PROVEN_ERR_INVALID_ARG;
    proven_err_t err = internal_name(name, nb);
    if (!proven_is_ok(err)) return err;
    return fsi_err(proven_sys_fs_remove_at(FSI_DIRH_SYS(dir), nb, kind == PROVEN_FS_TYPE_DIR));
}

proven_err_t proven_fs_rename_at(proven_fs_dirh_t from, proven_u8str_view_t from_name,
                                 proven_fs_dirh_t to, proven_u8str_view_t to_name, bool replace) {
    char fb[PROVEN_FS_NAME_MAX + 1], tb[PROVEN_FS_NAME_MAX + 1];
    if (!FSI_DIRH_OK(from) || !FSI_DIRH_OK(to)) return PROVEN_ERR_INVALID_ARG;
    proven_err_t err = internal_name(from_name, fb);
    if (proven_is_ok(err)) err = internal_name(to_name, tb);
    if (!proven_is_ok(err)) return err;
    if (replace) {
        /* ONE RULE FOR ALL THREE WHOLE-FILE REPLACEMENTS (above): proven_fs_rename keeps it, and so
         * does this - otherwise it is the hole through it. Read before, acted on after, as there. */
        proven_sys_fs_stat_t st = {0};
        proven_sys_fs_stat_result_t k = proven_sys_fs_stat_at(FSI_DIRH_SYS(to), tb, &st);
        if (k == PROVEN_SYS_FS_STAT_ERROR) return PROVEN_ERR_IO;
        if (k == PROVEN_SYS_FS_STAT_OK && st.is_regular && !st.is_link && (st.mode & 0200u) == 0u)
            return PROVEN_ERR_PERMISSION;
    }
    return fsi_err(proven_sys_fs_rename_at(FSI_DIRH_SYS(from), fb, FSI_DIRH_SYS(to), tb, replace));
}

proven_err_t proven_fs_stat_at(proven_fs_dirh_t dir, proven_u8str_view_t name, proven_fs_stat_t *out) {
    char nb[PROVEN_FS_NAME_MAX + 1];
    if (!FSI_DIRH_OK(dir) || !out) return PROVEN_ERR_INVALID_ARG;
    proven_err_t err = internal_name(name, nb);
    if (!proven_is_ok(err)) return err;
    proven_sys_fs_stat_t se = {0};
    proven_sys_fs_stat_result_t k = proven_sys_fs_stat_at(FSI_DIRH_SYS(dir), nb, &se);
    if (k == PROVEN_SYS_FS_STAT_NOT_FOUND) return PROVEN_ERR_NOT_FOUND;
    if (k != PROVEN_SYS_FS_STAT_OK) return PROVEN_ERR_IO;
    internal_stat_from_sys(&se, out);
    if (se.is_link) out->type = PROVEN_FS_TYPE_OTHER;   /* not followed: it is a link, not what it names */
    return PROVEN_OK;
}

proven_err_t proven_fs_fstat(proven_file_t file, proven_fs_stat_t *out) {
    if (!internal_file_is_valid(file) || !out) return PROVEN_ERR_INVALID_ARG;
    proven_sys_fs_stat_t se = {0};
    if (!proven_sys_fs_fstat(FSI_FILE_SYS(file), &se)) return PROVEN_ERR_IO;
    internal_stat_from_sys(&se, out);
    return PROVEN_OK;
}

proven_err_t proven_fs_dirh_stat(proven_fs_dirh_t dir, proven_fs_stat_t *out) {
    if (!FSI_DIRH_OK(dir) || !out) return PROVEN_ERR_INVALID_ARG;
    proven_sys_fs_stat_t se = {0};
    if (!proven_sys_fs_dirh_stat(FSI_DIRH_SYS(dir), &se)) return PROVEN_ERR_IO;
    internal_stat_from_sys(&se, out);
    return PROVEN_OK;
}

static bool internal_ns_ok(proven_u32 ns) { return ns <= 999999999u || ns == PROVEN_FS_TIME_KEEP; }

proven_err_t proven_fs_set_times(proven_file_t file, proven_i64 atime, proven_u32 atime_ns,
                                 proven_i64 mtime, proven_u32 mtime_ns) {
    if (!internal_file_is_valid(file) || !internal_ns_ok(atime_ns) || !internal_ns_ok(mtime_ns)) return PROVEN_ERR_INVALID_ARG;
    return fsi_err(proven_sys_fs_set_times(FSI_FILE_SYS(file), atime, atime_ns, mtime, mtime_ns));
}

proven_err_t proven_fs_set_times_at(proven_fs_dirh_t dir, proven_u8str_view_t name, proven_i64 atime,
                                    proven_u32 atime_ns, proven_i64 mtime, proven_u32 mtime_ns) {
    char nb[PROVEN_FS_NAME_MAX + 1];
    if (!FSI_DIRH_OK(dir) || !internal_ns_ok(atime_ns) || !internal_ns_ok(mtime_ns)) return PROVEN_ERR_INVALID_ARG;
    proven_err_t err = internal_name(name, nb);
    if (!proven_is_ok(err)) return err;
    return fsi_err(proven_sys_fs_set_times_at(FSI_DIRH_SYS(dir), nb, atime, atime_ns, mtime, mtime_ns));
}

proven_result_dir_t proven_fs_dir_open_dirh(proven_fs_dirh_t dir) {
    proven_result_dir_t res = {0};
    if (!FSI_DIRH_OK(dir)) { res.err = PROVEN_ERR_INVALID_ARG; return res; }
    proven_sys_dir_handle_t dh = proven_sys_fs_dir_open_dirh(FSI_DIRH_SYS(dir));
    if (!dh.internal) { res.err = PROVEN_ERR_IO; return res; }
    res.value.internal = dh.internal;
    return res;
}

proven_result_u8str_t proven_fs_final_name(proven_allocator_t alloc, proven_file_t file) {
    proven_result_u8str_t res = {0};
    if (!proven_alloc_is_valid(alloc) || !internal_file_is_valid(file)) { res.err = PROVEN_ERR_INVALID_ARG; return res; }
    bool unsupported = false;
    char small[1];
    size_t need = proven_sys_fs_final_name(FSI_FILE_SYS(file), small, 0, &unsupported);
    if (need == 0) { res.err = unsupported ? PROVEN_ERR_UNSUPPORTED : PROVEN_ERR_IO; return res; }
    /* The name can change between the two asks (a rename): ask again with the new length, a few times. */
    for (int tries = 0; tries < 4; ++tries) {
        proven_result_u8str_t s = proven_u8str_create(alloc, need);
        if (!proven_is_ok(s.err)) return s;
        size_t got = proven_sys_fs_final_name(FSI_FILE_SYS(file), (char *)s.value.internal.ptr, need, &unsupported);
        if (got == 0) { proven_u8str_destroy(alloc, &s.value); res.err = PROVEN_ERR_IO; return res; }
        if (got <= need) {
            s.value.internal.len = got;
            return s;
        }
        proven_u8str_destroy(alloc, &s.value);
        need = got;
    }
    res.err = PROVEN_ERR_IO;
    return res;
}

static bool internal_perms_ok(proven_fs_perms_t perms) {
    const proven_fs_perms_t supported =
        PROVEN_FS_PERM_OWNER_R | PROVEN_FS_PERM_OWNER_W | PROVEN_FS_PERM_OWNER_X |
        PROVEN_FS_PERM_GROUP_R | PROVEN_FS_PERM_GROUP_W | PROVEN_FS_PERM_GROUP_X |
        PROVEN_FS_PERM_OTHER_R | PROVEN_FS_PERM_OTHER_W | PROVEN_FS_PERM_OTHER_X;
    return ((proven_fs_perms_t)perms & ~supported) == 0;
}

proven_err_t proven_fs_fchmod(proven_file_t file, proven_fs_perms_t perms) {
    if (!internal_file_is_valid(file) || !internal_perms_ok(perms)) return PROVEN_ERR_INVALID_ARG;
    return fsi_err(proven_sys_fs_fchmod_checked(FSI_FILE_SYS(file), (unsigned int)perms));
}

proven_err_t proven_fs_chmod_at(proven_fs_dirh_t dir, proven_u8str_view_t name, proven_fs_perms_t perms) {
    char nb[PROVEN_FS_NAME_MAX + 1];
    if (!FSI_DIRH_OK(dir) || !internal_perms_ok(perms)) return PROVEN_ERR_INVALID_ARG;
    proven_err_t err = internal_name(name, nb);
    if (!proven_is_ok(err)) return err;
    return fsi_err(proven_sys_fs_chmod_at(FSI_DIRH_SYS(dir), nb, (unsigned int)perms));
}

static proven_result_u8str_t internal_readlink_loop(proven_allocator_t alloc, bool is_at,
                                                    proven_sys_dirh_t dir, const char *target) {
    proven_result_u8str_t res = {0};
    char small[1];
    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_OK;
    size_t need = is_at ? proven_sys_fs_readlink_at(dir, target, small, 0, &why)
                        : proven_sys_fs_readlink(target, small, 0, &why);
    if (why != PROVEN_SYS_FS_OPEN_OK) {
        res.err = fsi_err(why);
        return res;
    }
    if (need == 0) {
        return proven_u8str_create(alloc, 0);
    }
    for (int tries = 0; tries < 4; ++tries) {
        proven_result_u8str_t s = proven_u8str_create(alloc, need);
        if (!proven_is_ok(s.err)) return s;
        why = PROVEN_SYS_FS_OPEN_OK;
        size_t got = is_at ? proven_sys_fs_readlink_at(dir, target, (char *)s.value.internal.ptr, need, &why)
                           : proven_sys_fs_readlink(target, (char *)s.value.internal.ptr, need, &why);
        if (why != PROVEN_SYS_FS_OPEN_OK) {
            proven_u8str_destroy(alloc, &s.value);
            res.err = fsi_err(why);
            return res;
        }
        if (got == 0) {
            s.value.internal.len = 0;
            return s;
        }
        if (got <= need) {
            s.value.internal.len = got;
            return s;
        }
        proven_u8str_destroy(alloc, &s.value);
        need = got;
    }
    res.err = PROVEN_ERR_IO;
    return res;
}

proven_result_u8str_t proven_fs_readlink_at(proven_allocator_t alloc, proven_fs_dirh_t dir,
                                            proven_u8str_view_t name) {
    proven_result_u8str_t res = {0};
    char nb[PROVEN_FS_NAME_MAX + 1];
    if (!proven_alloc_is_valid(alloc) || !FSI_DIRH_OK(dir)) { res.err = PROVEN_ERR_INVALID_ARG; return res; }
    proven_err_t err = internal_name(name, nb);
    if (!proven_is_ok(err)) { res.err = err; return res; }
    return internal_readlink_loop(alloc, true, FSI_DIRH_SYS(dir), nb);
}

proven_result_u8str_t proven_fs_readlink(proven_allocator_t alloc, proven_u8str_view_t path) {
    proven_result_u8str_t res = {0};
    if (!proven_alloc_is_valid(alloc)) { res.err = PROVEN_ERR_INVALID_ARG; return res; }
    proven_internal_result_cstr_t p = internal_view_to_cstr(alloc, path);
    if (!proven_is_ok(p.err)) { res.err = p.err; return res; }
    res = internal_readlink_loop(alloc, false, (proven_sys_dirh_t){0}, p.value);
    fsi_cstr_free(alloc, p.value);
    return res;
}

proven_err_t proven_fs_set_attrs(proven_file_t file, proven_u32 mask, proven_u32 values) {
    if (!internal_file_is_valid(file) || (mask & ~PROVEN_SYS_FS_ATTR_ALL) != 0u) return PROVEN_ERR_INVALID_ARG;
    return fsi_err(proven_sys_fs_set_attrs(FSI_FILE_SYS(file), mask, values));
}

proven_err_t proven_fs_set_attrs_at(proven_fs_dirh_t dir, proven_u8str_view_t name,
                                    proven_u32 mask, proven_u32 values) {
    char nb[PROVEN_FS_NAME_MAX + 1];
    if (!FSI_DIRH_OK(dir) || (mask & ~PROVEN_SYS_FS_ATTR_ALL) != 0u) return PROVEN_ERR_INVALID_ARG;
    proven_err_t err = internal_name(name, nb);
    if (!proven_is_ok(err)) return err;
    return fsi_err(proven_sys_fs_set_attrs_at(FSI_DIRH_SYS(dir), nb, mask, values));
}

static void internal_statfs_from_sys(const proven_sys_fs_statfs_t *src, proven_fs_statfs_t *dst) {
    dst->total_bytes = src->total_bytes;
    dst->free_bytes = src->free_bytes;
    dst->avail_bytes = src->avail_bytes;
    dst->block_size = src->block_size;
    dst->max_name_bytes = src->max_name_bytes;
    dst->flags = src->flags;
}

proven_err_t proven_fs_statfs_dirh(proven_fs_dirh_t dir, proven_fs_statfs_t *out) {
    if (!FSI_DIRH_OK(dir) || !out) return PROVEN_ERR_INVALID_ARG;
    proven_sys_fs_statfs_t s = {0};
    proven_sys_fs_open_result_t why = proven_sys_fs_statfs_dirh(FSI_DIRH_SYS(dir), &s);
    if (why != PROVEN_SYS_FS_OPEN_OK) return fsi_err(why);
    internal_statfs_from_sys(&s, out);
    return PROVEN_OK;
}

proven_err_t proven_fs_statfs_file(proven_file_t file, proven_fs_statfs_t *out) {
    if (!internal_file_is_valid(file) || !out) return PROVEN_ERR_INVALID_ARG;
    proven_sys_fs_statfs_t s = {0};
    proven_sys_fs_open_result_t why = proven_sys_fs_statfs_file(FSI_FILE_SYS(file), &s);
    if (why != PROVEN_SYS_FS_OPEN_OK) return fsi_err(why);
    internal_statfs_from_sys(&s, out);
    return PROVEN_OK;
}

proven_err_t proven_fs_statfs(proven_allocator_t scratch, proven_u8str_view_t path, proven_fs_statfs_t *out) {
    if (!out) return PROVEN_ERR_INVALID_ARG;
    proven_internal_result_cstr_t p = internal_view_to_cstr(scratch, path);
    if (!proven_is_ok(p.err)) return p.err;
    proven_sys_fs_statfs_t s = {0};
    proven_sys_fs_open_result_t why = proven_sys_fs_statfs(p.value, &s);
    fsi_cstr_free(scratch, p.value);
    if (why != PROVEN_SYS_FS_OPEN_OK) return fsi_err(why);
    internal_statfs_from_sys(&s, out);
    return PROVEN_OK;
}

proven_err_t proven_fs_make_owner_only_at(proven_fs_dirh_t dir, proven_u8str_view_t name) {
    char nb[PROVEN_FS_NAME_MAX + 1];
    if (!FSI_DIRH_OK(dir)) return PROVEN_ERR_INVALID_ARG;
    proven_err_t err = internal_name(name, nb);
    if (!proven_is_ok(err)) return err;
    return fsi_err(proven_sys_fs_make_owner_only_at(FSI_DIRH_SYS(dir), nb));
}

proven_err_t proven_fs_is_owner_only_at(proven_fs_dirh_t dir, proven_u8str_view_t name, bool *out) {
    char nb[PROVEN_FS_NAME_MAX + 1];
    if (!out) return PROVEN_ERR_INVALID_ARG;
    *out = false;
    if (!FSI_DIRH_OK(dir)) return PROVEN_ERR_INVALID_ARG;
    proven_err_t err = internal_name(name, nb);
    if (!proven_is_ok(err)) return err;
    return fsi_err(proven_sys_fs_is_owner_only_at(FSI_DIRH_SYS(dir), nb, out));
}
