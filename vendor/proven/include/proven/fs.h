/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_FS_H
#define PROVEN_FS_H

#include "proven/types.h"
#include "proven/error.h"
#include "proven/u8str.h"
#include "proven/memory.h"
#include "proven/array.h"
#include "proven/scan.h"   /* proven_result_u64_t */

/**
 * @file fs.h
 * @brief High-level File System I/O interface.
 */

// We redefine this here for internal PAL coherence or just use void*
typedef struct {
    union {
        void *ptr;
        int   fd;
    } internal;
} proven_fs_handle_t;

typedef enum {
    PROVEN_FS_READ   = 1 << 0,
    PROVEN_FS_WRITE  = 1 << 1,
    PROVEN_FS_APPEND = 1 << 2,
    PROVEN_FS_CREATE = 1 << 3,
    PROVEN_FS_TRUNC  = 1 << 4,
    PROVEN_FS_CREATE_NEW = 1 << 5
} proven_fs_mode_t;

/*
 * Raw filesystem helpers do not sanitize untrusted paths, enforce root
 * confinement, or defend against symlink-race TOCTOU. Callers handling
 * untrusted paths must validate them first.
 */

typedef enum {
    PROVEN_FS_TYPE_FILE,
    PROVEN_FS_TYPE_DIR,
    PROVEN_FS_TYPE_OTHER
} proven_fs_type_t;

/**
 * @brief Metadata for a single filesystem entry.
 */
typedef struct {
    proven_u8str_t   name; // Owned by the list/caller context
    proven_fs_type_t type;
    proven_size_t    size;
} proven_fs_entry_t;

/**
 * @brief Opaque handle representing an open file.
 */
typedef proven_fs_handle_t proven_file_t;

typedef struct {
    proven_err_t  err;
    proven_file_t value;
} proven_result_file_t;

// -------------------------------------------------------------
// Core File Operations
// -------------------------------------------------------------

/**
 * @brief Opens a file at the specified path with the given mode.
 */
[[nodiscard]]
proven_result_file_t proven_fs_open(proven_allocator_t scratch, proven_u8str_view_t path, proven_fs_mode_t mode);
/*
 * @note A failure says WHICH failure: PROVEN_ERR_NOT_FOUND when the name is not there,
 *       PROVEN_ERR_PERMISSION when the caller may not, PROVEN_ERR_BUSY when something else
 *       holds it, PROVEN_ERR_EXISTS when PROVEN_FS_CREATE_NEW found the name already
 *       there. Everything else is PROVEN_ERR_IO. These used to be one code, and one code is
 *       one a caller cannot act on: asking the user, retrying, choosing another name and
 *       giving up are different answers.
 */

/**
 * @brief Closes an open file handle, and tells you whether the OS was happy about it.
 *
 * `close()` is the LAST chance a filesystem has to report that a write did not land, and
 * on NFS, CIFS and quota-enforcing filesystems it is the ONLY chance: the bytes were
 * buffered, `write()` returned success, and the failure surfaces here or nowhere. This
 * used to return `void`. `proven_fs_write_file` therefore returned `PROVEN_OK` for a file
 * the filesystem had just refused to write, and `write_file_atomic` went ahead and
 * renamed the temp over the target, publishing content the disk had rejected.
 *
 * On a file you only read from, a close failure is not data loss and `(void)`-ing it is
 * reasonable. On a file you wrote to, it is the report.
 */
[[nodiscard]]
proven_err_t proven_fs_close(proven_file_t file);

/**
 * @brief Reads data from an open file into a mutable slice.
 */
[[nodiscard]]
proven_result_size_t proven_fs_read(proven_file_t file, proven_mem_mut_t dest);

/**
 * @brief Writes data from a view into an open file.
 */
[[nodiscard]]
proven_result_size_t proven_fs_write(proven_file_t file, proven_mem_view_t src);

/**
 * @brief Writes the entire src view into an open file, retrying on partial writes.
 */
[[nodiscard]]
proven_err_t proven_fs_write_all(proven_file_t file, proven_mem_view_t src);

/**
 * @brief Retrieves the size of an open file in bytes.
 *
 * @note This is the file's length, not the write cursor. Use proven_fs_tell for
 *       the position.
 */
[[nodiscard]]
proven_result_size_t proven_fs_size(proven_file_t file);

// -------------------------------------------------------------
// Position, size, and durability
// -------------------------------------------------------------

typedef enum {
    PROVEN_FS_SEEK_SET = 0,   /**< from the beginning of the file */
    PROVEN_FS_SEEK_CUR = 1,   /**< from the current position */
    PROVEN_FS_SEEK_END = 2    /**< from the end; a negative offset goes backwards */
} proven_fs_whence_t;

/**
 * @brief Moves the file position. Returns the resulting absolute offset.
 *
 * @note A handle that cannot seek - a pipe, a FIFO, a terminal - returns
 *       PROVEN_ERR_UNSUPPORTED, not PROVEN_ERR_IO. Not being seekable is a
 *       property of the thing, not a failure of the call, and code that adapts to
 *       it needs to be able to tell the two apart.
 * @note Seeking past the end of a file is legal and does not extend it; a write
 *       there does, leaving a hole.
 */
[[nodiscard]]
proven_result_u64_t proven_fs_seek(proven_file_t file, proven_i64 offset, proven_fs_whence_t whence);

/**
 * @brief Returns the current file position without moving it.
 */
[[nodiscard]]
proven_result_u64_t proven_fs_tell(proven_file_t file);

/**
 * @brief Sets the file's length, growing it with zeros or discarding the tail.
 *
 * @note This is O(1). Truncating used to require reading the whole file and
 *       rewriting the part you wanted to keep - an O(n) copy for an O(1)
 *       operation - because there was no way to say this.
 * @note The file position is unchanged. If it now sits past the end, that is
 *       allowed; a write there extends the file again.
 */
[[nodiscard]]
proven_err_t proven_fs_truncate(proven_file_t file, proven_u64 length);

/**
 * @brief Reads at an absolute offset without moving the file position.
 *
 * @note This is what makes concurrent reads of one file handle safe: two threads
 *       sharing a handle cannot race on a cursor that neither of them moves.
 * @note Same EOF contract as proven_fs_read: end of file is PROVEN_ERR_EOF, not a
 *       zero-byte success.
 * @note Not available on a pipe: PROVEN_ERR_UNSUPPORTED.
 */
[[nodiscard]]
proven_result_size_t proven_fs_pread(proven_file_t file, proven_mem_mut_t dest, proven_u64 offset);

/**
 * @brief Writes at an absolute offset without moving the file position.
 *
 * @note May write fewer bytes than requested, like proven_fs_write.
 * @note Not available on a pipe: PROVEN_ERR_UNSUPPORTED.
 */
[[nodiscard]]
proven_result_size_t proven_fs_pwrite(proven_file_t file, proven_mem_view_t src, proven_u64 offset);

/**
 * @brief Forces this file's data to the storage device (fsync).
 *
 * Until now the library had no way to do this at any price: it imported no fsync
 * and no fdatasync, so a caller who wanted their bytes on the platter simply could
 * not ask. The old proven_sysio_flush was not it - it did nothing, and it is gone;
 * pushing a buffered writer's bytes to the OS is proven_writer_flush, and pushing the
 * OS's bytes to the disk is this call. They are different things and now say so.
 *
 * @note This is expensive, and it is meant to be. Call it when you have decided
 *       that losing the data would be worse than the wait.
 */
[[nodiscard]]
proven_err_t proven_fs_sync(proven_file_t file);

/**
 * @brief Forces a directory's own metadata to the storage device.
 *
 * A rename is only durable once the *directory* has reached the disk. So an atomic
 * rewrite that must survive a power cut needs both: sync the new file's data, then
 * rename, then sync the directory the rename happened in. Syncing the file alone
 * leaves a window in which the data is safe and the name that points at it is not.
 *
 * @note POSIX only in effect. On Windows a directory handle cannot be flushed this
 *       way, and this returns PROVEN_ERR_UNSUPPORTED rather than pretending.
 */
[[nodiscard]]
proven_err_t proven_fs_sync_dir(proven_allocator_t scratch, proven_u8str_view_t path);

// -------------------------------------------------------------
// Advanced Filesystem Management
// -------------------------------------------------------------

/**
 * @brief Renames or moves a file/directory from src to dest.
 * @return PROVEN_ERR_NOT_FOUND when `src`, or the directory of `dest`, is not there;
 *         PROVEN_ERR_PERMISSION for a protected destination; PROVEN_ERR_BUSY when something
 *         holds it; PROVEN_ERR_UNSUPPORTED when `src` and `dest` are on different file systems -
 *         a rename never copies; PROVEN_ERR_IO otherwise.
 */
[[nodiscard]]
proven_err_t proven_fs_rename(proven_allocator_t scratch, proven_u8str_view_t src, proven_u8str_view_t dest);

/**
 * @brief Deletes a file, or an empty directory, at the specified path.
 *
 * Like POSIX remove(): an empty directory goes too, on Windows as well. A non-empty one is
 * PROVEN_ERR_INVALID_STATE. A symlink is removed, never what it points to.
 */
[[nodiscard]]
proven_err_t proven_fs_remove(proven_allocator_t scratch, proven_u8str_view_t path);

/**
 * @brief Copies the bytes of the file at `src` to `dest`, creating or truncating `dest`.
 *
 * @note Not staged: the copy writes `dest` in place, so a failure part way through (a full
 *       disk, a read error) leaves `dest` holding part of the source. Copy into a name of
 *       your own and proven_fs_rename it over `dest` when a reader must never see that.
 * @note Symbolic links are followed at both ends: a symlinked `src` copies the file it points
 *       to, and a symlinked `dest` is written through to its target.
 * @note `dest` gets the source's permission bits. A `src` and `dest` that are the same file
 *       (the same path, or two hard links to one file) are PROVEN_ERR_INVALID_ARG and nothing
 *       is touched.
 * @note A read-only `dest` is refused with PROVEN_ERR_PERMISSION - see "ONE RULE FOR ALL THREE
 *       WHOLE-FILE REPLACEMENTS" below, which covers this function too.
 * @param temp_alloc Allocator for the path conversions and the 64 KiB copy buffer.
 */
[[nodiscard]]
proven_err_t proven_fs_copy(proven_allocator_t temp_alloc, proven_u8str_view_t src, proven_u8str_view_t dest);

/**
 * @brief Creates one directory. Its parent must exist.
 * @return PROVEN_ERR_EXISTS when the name is already taken - by a directory or by anything
 *         else; PROVEN_ERR_NOT_FOUND when the parent is not there; PROVEN_ERR_PERMISSION when
 *         the parent refuses it; PROVEN_ERR_IO otherwise.
 */
[[nodiscard]]
proven_err_t proven_fs_mkdir(proven_allocator_t scratch, proven_u8str_view_t path);

/**
 * @brief Creates a directory and every missing directory above it.
 *
 * A level that is already a directory is not an error, so the call may be repeated and two
 * callers may race to create the same path. A level that exists and is NOT a directory - a
 * file, a link to nothing - stops the call. Directories created before a failure are left
 * in place. A trailing separator is ignored; `.` and `..` are passed to the platform as written.
 *
 * @param scratch Allocator for the path conversions; nothing is kept.
 * @return PROVEN_OK when `path` is a directory afterwards; PROVEN_ERR_EXISTS when something
 *         that is not a directory is in the way; PROVEN_ERR_PERMISSION when a level refuses the
 *         creation; PROVEN_ERR_INVALID_ARG for the empty path; otherwise what proven_fs_mkdir
 *         returned for the level that failed.
 */
[[nodiscard]]
proven_err_t proven_fs_mkdir_all(proven_allocator_t scratch, proven_u8str_view_t path);

/**
 * @brief Removes an empty directory.
 * @return PROVEN_ERR_NOT_FOUND when the name is not there; PROVEN_ERR_PERMISSION when the
 *         parent refuses it; PROVEN_ERR_BUSY when the platform reports the directory in use;
 *         PROVEN_ERR_INVALID_STATE when the directory is not empty - empty it first;
 *         PROVEN_ERR_IO otherwise.
 */
[[nodiscard]]
proven_err_t proven_fs_rmdir(proven_allocator_t scratch, proven_u8str_view_t path);

// -------------------------------------------------------------
// Directory Iteration
// -------------------------------------------------------------

// -------------------------------------------------------------
// Streaming directory iteration
// -------------------------------------------------------------

typedef struct {
    void *internal;
} proven_fs_dir_t;

typedef struct {
    proven_err_t    err;
    proven_fs_dir_t value;
} proven_result_dir_t;

/**
 * @brief A directory entry, borrowed.
 *
 * @note `name` points into the iterator's own storage and is valid only until the
 *       next proven_fs_dir_next. Copy it if it must outlive that. Borrowing is the
 *       point: it is what lets a million-entry directory be walked without a
 *       million allocations.
 */
typedef struct {
    proven_u8str_view_t name;
    proven_fs_type_t    type;
    proven_size_t       size;

    /**
     * @brief This entry was reached through a symlink. `type` still describes the TARGET.
     *
     * You need both facts, and they are different facts. `type` follows the link so that a
     * listing and proven_fs_stat agree about what a thing is. `is_symlink` says how you got
     * there - and a tree walker has to know, because following a symlinked directory can
     * walk it straight out of the tree it was asked about.
     */
    bool is_symlink;
} proven_fs_dir_entry_t;

/**
 * @brief Opens a directory for streaming iteration.
 *
 * proven_fs_list reads the WHOLE directory before the caller sees any of it:
 * measured on 50,000 entries, 189 ms, +4.2 MB of resident memory and 50,008
 * allocations, with nothing visible until the last entry was read. That is fine for
 * a config directory and useless for a mail spool.
 *
 * This walks it one entry at a time and allocates nothing per entry.
 */
[[nodiscard]]
proven_result_dir_t proven_fs_dir_open(proven_allocator_t scratch, proven_u8str_view_t path);

/**
 * @brief Next entry, or PROVEN_ERR_EOF when the directory is exhausted.
 *
 * @note The returned name is borrowed; see proven_fs_dir_entry_t.
 *
 * @note `type` FOLLOWS symlinks, exactly as proven_fs_stat does - a symlink to a regular
 *       file is PROVEN_FS_TYPE_FILE, and a symlink to a directory is PROVEN_FS_TYPE_DIR.
 *       That consistency is deliberate: the walk used to report a perfectly ordinary file
 *       as PROVEN_FS_TYPE_OTHER because it was reached through a link, while `stat` on the
 *       same path said FILE, and a caller filtering on `type == FILE` skipped files it
 *       could open and read.
 *
 *       The consequence you must handle: **a recursive walker can loop.** A symlink
 *       pointing at an ancestor directory is a cycle, and the type says DIR. Guard it the
 *       way every tree walker does - carry a depth limit, or remember (dev, ino) pairs
 *       from proven_fs_stat and refuse to descend into one you have already seen.
 *
 *       A DANGLING symlink, and anything else that is neither a regular file nor a
 *       directory (a FIFO, a socket, a device), is PROVEN_FS_TYPE_OTHER. A dangling link
 *       cannot be opened at all, so calling it a file would be the lie this note exists to
 *       prevent.
 */
[[nodiscard]]
proven_err_t proven_fs_dir_next(proven_fs_dir_t *dir, proven_fs_dir_entry_t *out_entry);
/*
 * @note Names are text, strictly: an entry whose name is not valid UTF-8 (POSIX) or holds a
 *       lone surrogate (Windows) is PROVEN_ERR_INVALID_ENCODING, with an empty `name` and the
 *       other fields filled in. Nothing is substituted - a U+FFFD in its place would name a
 *       different file, or none - and the next call goes on with the next entry.
 */

void proven_fs_dir_close(proven_fs_dir_t *dir);

// -----------------------------------------------------------------------------
// Recursive walk
// -----------------------------------------------------------------------------

/** @brief Descend without limit - as far as PROVEN_FS_WALK_DEPTH_LIMIT allows. */
#define PROVEN_FS_WALK_UNLIMITED ((proven_size_t)-1)

/**
 * @brief The deepest the walk can go, ever: its stack of open directories is fixed.
 *
 * A directory deeper than this is reported with PROVEN_ERR_OUT_OF_BOUNDS, naming the
 * directory - it is NOT silently skipped. Stopping quietly at the limit would mean a tree
 * 300 levels deep came back with 256 entries and a clean end-of-walk: a hidden subtree,
 * reported as success, which is the one thing this API exists not to do.
 */
#define PROVEN_FS_WALK_DEPTH_LIMIT ((proven_size_t)256)

typedef struct {
    /**
     * @brief Full path, from the root the walk was opened on. Borrowed.
     *
     * Valid until the next call to proven_fs_walk_next or _close. Copy it if you need it
     * to outlive the step - the walk reuses one buffer, which is what lets a walk of a
     * million entries cost one allocation instead of a million.
     */
    proven_u8str_view_t path;

    /** @brief The last component of `path`. Borrowed, same lifetime. */
    proven_u8str_view_t name;

    /** @brief FILE, DIR, or OTHER - and it follows symlinks, exactly as proven_fs_stat does. */
    proven_fs_type_t type;

    /** @brief Size in bytes for a regular file; 0 otherwise. */
    proven_size_t size;

    /** @brief 0 for an entry directly inside the root, 1 for one level down, and so on. */
    proven_size_t depth;

    /** @brief Reached through a symlink. `type` describes the target; the walk does not enter it. */
    bool is_symlink;
} proven_fs_walk_entry_t;

typedef struct {
    void *internal;
} proven_fs_walk_t;

typedef struct {
    proven_err_t    err;
    proven_fs_walk_t value;
} proven_result_walk_t;

/**
 * @brief Opens a recursive, pre-order walk of `root`.
 *
 * The walk that proven_fs_dir_* deliberately does not give you, with the three things a
 * recursive walker gets wrong:
 *
 * - **It cannot loop, and it cannot escape - even under a race.** The walk never descends
 *   THROUGH a symlink. A symlinked directory is still REPORTED (it exists, `type` is DIR,
 *   `is_symlink` is true, and hiding it would be its own lie) - it is simply not entered.
 *   That one rule buys both guarantees: a link pointing at an ancestor cannot loop the walk,
 *   and a link pointing anywhere else cannot walk you out of the tree you asked about.
 *
 *   The descent is fd-relative and refuses to follow a symlink (`openat(parent, name,
 *   O_NOFOLLOW)` where the platform has it), so this holds even against a TOCTOU attacker:
 *   an entry that is a real directory when it is listed and a symlink when it is entered
 *   makes the descent FAIL - reported as that directory's error - rather than following the
 *   swapped link out of the tree. (Both this and the "follow, but stop at a cycle" first
 *   draft that quietly walked all of /tmp were found by the contract's own audit.)
 *
 *   Belt and braces: the walk also carries the (dev, ino) of every directory on the current
 *   path and refuses to descend into one it is already inside, which covers the loops a
 *   symlink is not needed for - bind mounts, and the hardlinked directories some
 *   filesystems still allow.
 *
 * - **It does not hide what it could not read.** A directory the walk cannot open is
 *   reported: proven_fs_walk_next returns that directory's error, with `out_entry` filled
 *   in so you know which one it was, and the walk goes on from the next sibling. A tree
 *   walker that silently skips an unreadable directory is how a backup misses a subtree
 *   and reports success.
 *
 * - **Its memory is bounded by DEPTH, not by breadth.** One open directory handle and one
 *   (dev, ino) pair per level of the current path, plus a single reused path buffer. A
 *   directory of a million entries costs no more than a directory of ten.
 *
 * @param alloc     Allocator for the walk's own state. Freed by proven_fs_walk_close.
 * @param root      The directory to walk. Not itself reported; its contents are.
 * @param max_depth How far to descend. 0 reports only the entries directly inside `root`
 *                  and descends nowhere; PROVEN_FS_WALK_UNLIMITED has no limit. A directory
 *                  at the limit is still REPORTED (it is an entry); it is not descended into.
 *
 * @note Not thread-safe, like every other handle in this library. One walk per thread.
 */
[[nodiscard]]
proven_result_walk_t proven_fs_walk_open(proven_allocator_t alloc, proven_u8str_view_t root,
                                         proven_size_t max_depth);

/**
 * @brief The next entry in pre-order, or PROVEN_ERR_EOF when the walk is finished.
 *
 * A directory is reported BEFORE its contents. On an error that belongs to one directory
 * (it could not be opened, or its read failed), the error is returned and `out_entry`
 * describes that directory; call again to continue with the rest of the tree.
 *
 * An entry whose name is not valid text is PROVEN_ERR_INVALID_ENCODING with `path` naming
 * the directory it is in and an empty `name`; it is not descended into, and the next call
 * continues in the same directory.
 */
[[nodiscard]]
proven_err_t proven_fs_walk_next(proven_fs_walk_t *walk, proven_fs_walk_entry_t *out_entry);

void proven_fs_walk_close(proven_fs_walk_t *walk);

/**
 * @brief Lists the contents of a directory into an array of proven_fs_entry_t.
 * @note This uses the provided allocator to store strings for entry names.
 *       Entries should be sorted by name by default.
 * @note All or nothing: a failed read is PROVEN_ERR_IO, and an entry whose name is not valid
 *       text (bytes that are not UTF-8 on POSIX, a lone surrogate on Windows) makes the whole
 *       call PROVEN_ERR_INVALID_ENCODING - leaving it out would be a listing that hides a
 *       file. To list such a directory anyway, use proven_fs_dir_next, which reports that
 *       one entry and goes on.
 */
[[nodiscard]]
proven_result_array_t proven_fs_list(proven_allocator_t alloc, proven_u8str_view_t path);

/**
 * @brief Destroys an array of proven_fs_entry_t, freeing all internal strings.
 */
void proven_fs_list_destroy(proven_allocator_t alloc, proven_array_t *list);

// -------------------------------------------------------------
// Permissions & Locking
// -------------------------------------------------------------

/**
 * @brief Portable file permissions (POSIX-style bitmask).
 */
typedef enum {
    PROVEN_FS_PERM_OWNER_R = 1 << 8,
    PROVEN_FS_PERM_OWNER_W = 1 << 7,
    PROVEN_FS_PERM_OWNER_X = 1 << 6,
    PROVEN_FS_PERM_GROUP_R = 1 << 5,
    PROVEN_FS_PERM_GROUP_W = 1 << 4,
    PROVEN_FS_PERM_GROUP_X = 1 << 3,
    PROVEN_FS_PERM_OTHER_R = 1 << 2,
    PROVEN_FS_PERM_OTHER_W = 1 << 1,
    PROVEN_FS_PERM_OTHER_X = 1 << 0,
    PROVEN_FS_PERM_DEFAULT = PROVEN_FS_PERM_OWNER_R | PROVEN_FS_PERM_OWNER_W | PROVEN_FS_PERM_GROUP_R | PROVEN_FS_PERM_OTHER_R
} proven_fs_perms_t;

/**
 * @brief Lock types for file synchronization.
 */
typedef enum {
    PROVEN_FS_LOCK_SHARED,    // Read lock (Multiple readers allowed)
    PROVEN_FS_LOCK_EXCLUSIVE, // Write lock (Only one owner allowed)
    PROVEN_FS_LOCK_UNLOCK     // Release lock
} proven_fs_lock_type_t;

/**
 * @brief Set file permissions.
 * @return PROVEN_ERR_INVALID_ARG for a bit outside the nine permission bits;
 *         PROVEN_ERR_NOT_FOUND when the name is not there; PROVEN_ERR_PERMISSION when the
 *         caller may not change it; PROVEN_ERR_IO otherwise.
 */
[[nodiscard]]
proven_err_t proven_fs_chmod(proven_allocator_t scratch, proven_u8str_view_t path, proven_fs_perms_t perms);

/**
 * @brief Apply or release a file lock.
 * @return PROVEN_ERR_BUSY when `wait` is false and another holder has a conflicting lock -
 *         nothing is wrong and the call may be made again; PROVEN_ERR_INVALID_ARG for an
 *         unknown `type`; PROVEN_ERR_IO otherwise.
 */
[[nodiscard]]
proven_err_t proven_fs_lock(proven_file_t file, proven_fs_lock_type_t type, bool wait);

#define PROVEN_FS_PATH_SEP '/'

/**
 * @brief Detailed file information.
 */
typedef struct {
    proven_size_t size;
    proven_fs_type_t type;
    proven_fs_perms_t perms;  /* permission bits only; the file type is in `type` */
    proven_i64 created_at;
    proven_i64 modified_at;
    unsigned long long dev;
    unsigned long long ino;
    unsigned long long uid;   /* owner id: POSIX st_uid; 0 on Windows (no uid/gid) */
    unsigned long long gid;   /* group id: POSIX st_gid; 0 on Windows */
    proven_u32 modified_ns;   /* nanoseconds past `modified_at`, 0 to 999,999,999, as fine as the file system keeps */
} proven_fs_stat_t;

/**
 * @brief Get detailed file/directory information.
 *
 * @note `perms` carries only the nine permission bits, so it can be handed
 *       straight back to proven_fs_chmod. It used to carry the raw POSIX
 *       st_mode, whose file-type bits chmod rejects - which made the obvious
 *       round-trip fail for every real file. Read the file type from `type`.
 */
[[nodiscard]]
proven_err_t proven_fs_stat(proven_allocator_t scratch, proven_u8str_view_t path, proven_fs_stat_t *out_stat);

/**
 * @brief Create a symbolic link at `linkpath` that points to `target`.
 *
 * A relative `target` is relative to the directory that holds the link, not to the current
 * directory - on every platform, because that is how the link is followed.
 *
 * @note Windows: a link to a directory is created as a directory link (a file link to a
 *       directory cannot be entered). The kind is fixed at creation from the target as the link
 *       sees it; a target that does not exist yet gets a file link. '/' in the target is stored
 *       as '\\'. Creating symlinks needs Developer Mode or the symlink privilege.
 * @return PROVEN_ERR_PERMISSION when the platform refuses the privilege, PROVEN_ERR_NOT_FOUND
 *         when the link's directory does not exist, PROVEN_ERR_IO otherwise.
 */
[[nodiscard]]
proven_err_t proven_fs_symlink(proven_allocator_t scratch, proven_u8str_view_t target, proven_u8str_view_t linkpath);

/**
 * @brief Create a hard link.
 * @return PROVEN_ERR_EXISTS when `newpath` is already taken; PROVEN_ERR_NOT_FOUND when
 *         `oldpath`, or the directory of `newpath`, is not there; PROVEN_ERR_PERMISSION when
 *         the platform refuses it; PROVEN_ERR_UNSUPPORTED when the two names are on different
 *         file systems - copy instead; PROVEN_ERR_IO otherwise.
 */
[[nodiscard]]
proven_err_t proven_fs_link(proven_allocator_t scratch, proven_u8str_view_t oldpath, proven_u8str_view_t newpath);

/**
 * @brief Check if a path is absolute.
 */
[[nodiscard]]
bool proven_fs_is_absolute(proven_u8str_view_t path);

// -------------------------------------------------------------
// Utility Wrappers
// -------------------------------------------------------------

/**
 * @brief Reads the entire contents of a file into a newly allocated buffer.
 *
 * @note Reads to EOF, not to a pre-measured size. The file's reported size only
 *       seeds the initial capacity, so a regular file is still read in one
 *       allocation and one pass - but a source whose size cannot be known up
 *       front (pipe, FIFO, /proc entry, character device) is read correctly
 *       rather than returning empty, and a regular file that grows mid-read is
 *       not silently truncated.
 * @note An empty source yields `{.ptr = NULL, .size = 0}` with PROVEN_OK.
 * @note A regular file of known size costs exactly one allocation: EOF is
 *       confirmed with a one-byte probe rather than by growing the buffer.
 *       The buffer only grows if the source really does outrun its reported
 *       size. If the final shrink realloc fails, the larger allocation is
 *       returned with `value.size` correctly set to the bytes read.
 * @warning No bound: it reads until the source ends. Use it on a path you trust. A path that
 *       names /dev/zero, a FIFO whose writer never stops, or simply a file far larger than
 *       expected grows the allocation until the allocator refuses - with the heap allocator,
 *       possibly the whole machine's memory first. For a path from outside the program use
 *       proven_fs_read_all_bounded. (An arena allocator bounds the read by its own size.)
 */
[[nodiscard]]
proven_result_mem_mut_t proven_fs_read_all(proven_allocator_t alloc, proven_u8str_view_t path);

/**
 * @brief proven_fs_read_all, refusing a source larger than `max_bytes`.
 *
 * For a path you do not control. A file whose reported size is larger is refused before
 * anything is allocated; a source whose size cannot be known or is wrong (a FIFO, /proc,
 * /dev/zero, a file growing under the read) is refused as soon as byte `max_bytes + 1`
 * arrives, so the buffer never grows past `max_bytes`.
 *
 * @return PROVEN_ERR_OUT_OF_BOUNDS, and no buffer, when the source holds more than
 *         `max_bytes` bytes. A source of exactly `max_bytes` bytes is read. Otherwise the
 *         same results as proven_fs_read_all.
 */
[[nodiscard]]
proven_result_mem_mut_t proven_fs_read_all_bounded(proven_allocator_t alloc, proven_u8str_view_t path,
                                                   proven_size_t max_bytes);

/**
 * @brief Reads the entire contents of a file into a newly allocated owned string.
 *
 * The whole-file read most callers actually want: the result is a
 * NUL-terminated `proven_u8str_t`, so `proven_u8str_as_view` and
 * `proven_u8str_as_cstr` work on it without a second copy. The terminator is
 * reserved up front, so this costs no extra allocation over proven_fs_read_all.
 *
 * @note Contents are not validated as UTF-8; the bytes are returned as they are.
 * @note Same EOF and allocator semantics as proven_fs_read_all - and the same warning: no
 *       bound, so only for a path you trust.
 * @note Destroy the result with proven_u8str_destroy.
 */
[[nodiscard]]
proven_result_u8str_t proven_fs_read_all_u8str(proven_allocator_t alloc, proven_u8str_view_t path);

/*
 * ONE RULE FOR ALL THREE WHOLE-FILE REPLACEMENTS
 * ----------------------------------------------
 * proven_fs_write_file, proven_fs_write_file_atomic, proven_fs_write_file_durable and
 * proven_fs_copy all REFUSE a destination whose owner-write bit is clear, with
 * PROVEN_ERR_PERMISSION, and leave it exactly as it was.
 *
 * That bit is the only place either platform records "do not write this file": mode 0200
 * on POSIX, the READONLY attribute on Windows, reported through the same bit.
 *
 * It is a rule because it used to be three answers to one question, on ONE platform:
 * write_file refused (it opens the destination for writing), write_file_atomic succeeded
 * (rename asks the DIRECTORY for permission, so the mark was never consulted), and copy
 * succeeded AND left the file writable afterwards, because it carried the source's mode
 * across - a protection the user set, gone, with nothing saying so. Which of the three a
 * caller happened to reach for is not a decision about permissions.
 *
 * A caller who means it lifts the mark and calls again; that is one line, and it is
 * visible. The refusal is deliberately the recoverable direction: replacing a protected
 * file by accident is not.
 *
 * proven_fs_rename obeys it too, and has to: it REPLACES the destination, and it is what
 * the atomic write is built on - so without it a caller refused by one function got the
 * same result from the other, and the rule was one line of caller code from being void.
 *
 * proven_fs_remove is deliberately NOT covered. Deleting a name is a directory operation
 * and POSIX has never let the file's own mode have a say in it; refusing there would break
 * ordinary cleanup of read-only files for a rule about writing. The platforms do differ -
 * Windows will not delete a read-only file - so remove reports that difference as
 * PROVEN_ERR_PERMISSION rather than hiding it behind an I/O error.
 *
 * A destination another process holds open is PROVEN_ERR_BUSY, not PROVEN_ERR_PERMISSION -
 * it is in use, not protected, and may work on the next try.
 *
 * A reader that allowed delete sharing (as proven_fs_open does) does NOT block it: the
 * file is replaced and the reader keeps the old bytes, on POSIX and on Windows 10 1809 or
 * later (the POSIX-semantics rename). Where that rename is unsupported - older Windows,
 * FAT/exFAT and many network volumes - the library falls back to MoveFileExW, which refuses
 * while ANY handle is open; that refusal is PROVEN_ERR_BUSY. Windows reports "busy" and
 * "protected" alike as "access denied" there, so the library asks the file which it was:
 * a best reading of the moment after the refusal.
 *
 * What this is NOT: a security boundary. The mode is read before the work and acted on
 * after it, so a mode that changes in between is not caught, and anyone who can chmod the
 * file can lift the mark. It is a guard against destroying protected data by accident,
 * and it is only that.
 */

/**
 * @brief Writes a buffer to a path in one call, creating or truncating the file.
 *
 * @note Not atomic: a reader can observe a partially written file, and a failure
 *       mid-write leaves the file truncated. Use proven_fs_write_file_atomic
 *       when a concurrent reader must never see a half-written file.
 */
[[nodiscard]]
proven_err_t proven_fs_write_file(proven_allocator_t scratch, proven_u8str_view_t path, proven_mem_view_t data);

/**
 * @brief Writes a buffer to a path via a sibling temp file and a rename.
 *
 * A concurrent reader sees either the entire old file or the entire new one,
 * never a partial write. On any failure the temp file is removed and the
 * original file is left untouched.
 *
 * @note Permissions are preserved. If the target exists, its mode is copied onto
 *       the temp file before the rename, so rewriting a 0600 file does not
 *       republish it as 0644. A new file gets the process default, as with
 *       proven_fs_write_file.
 * @note Atomic with respect to readers, not durable across power loss: proven
 *       exposes no fsync, so the rename may reach the disk before the data.
 * @note Replaces, rather than follows, a symbolic link at `path`: the rename
 *       leaves a regular file where the link was. proven_fs_write_file writes
 *       *through* the link instead. Pick accordingly.
 * @note Needs write permission on the containing directory, and a filesystem
 *       where the temp sibling and the target share a mount (they always do,
 *       since the temp file is created next to the target).
 * @note The temp file is named `<path>.pvtmp` plus 13 random characters from
 *       `0-9a-v` (the basename is shortened first if the result would not fit the
 *       filesystem's name limit). The name is unpredictable, so neither leftovers
 *       nor names planted by another user can block the write; a name that is
 *       taken is skipped. PROVEN_ERR_EXISTS means sixteen random names in a row
 *       were taken, which does not happen by chance.
 * @note A writer killed between creating the temp file and renaming it leaves the
 *       temp file behind, and the library never removes one it did not just create:
 *       it cannot tell a stale file from another writer's file in progress. A
 *       long-running program that cares can list the directory and remove old
 *       entries for which proven_fs_is_staging_name is true, using its own idea of
 *       "old".
 */
[[nodiscard]]
proven_err_t proven_fs_write_file_atomic(proven_allocator_t scratch, proven_u8str_view_t path, proven_mem_view_t data);

/**
 * @brief Like proven_fs_write_file_atomic, but the bytes are on the disk before it
 *        returns.
 *
 * Atomicity and durability are different promises, and conflating them is how data
 * gets lost. `write_file_atomic` guarantees that a *reader* never sees a half-written
 * file. It does not guarantee that the file survives a power cut - the kernel may
 * still be holding the bytes, and the rename may reach the disk before the data it
 * points at.
 *
 * This call closes that window, in the only order that works:
 *
 *   1. write the temp file, then **fsync it** - the data is on the disk;
 *   2. rename it over the target - readers now see the new file, atomically;
 *   3. **fsync the directory** - the rename itself is now on the disk.
 *
 * Syncing the file but not the directory leaves a crash window in which the bytes are
 * safe and the name that points at them is not, which is the corruption an atomic
 * write exists to prevent.
 *
 * @note This is slow, and it is meant to be: it waits for the storage device, twice.
 *       Use it when losing the write would be worse than the wait, and use
 *       proven_fs_write_file_atomic when it would not.
 * @note On a platform with no directory sync (Windows), step 3 is skipped rather than
 *       failing the write: the write did happen and is atomic; only the
 *       crash-durability of the rename is unavailable.
 */
[[nodiscard]]
proven_err_t proven_fs_write_file_durable(proven_allocator_t scratch, proven_u8str_view_t path, proven_mem_view_t data);

/**
 * @brief True when `name` ends the way a staging file of proven_fs_write_file_atomic or
 *        proven_fs_write_file_durable ends: `.pvtmp` and 13 characters from `0-9a-v`, or
 *        `.pvtmp` and two decimal digits (the names versions before 0.6.0 used).
 *
 * For a cleanup job that removes temp files left by writers that were killed mid-write. Pass
 * a basename or a whole path; only the end is examined. A true result says the name has the
 * shape, not that the file is abandoned: a writer may be filling it right now, so remove only
 * entries older than the longest write you expect.
 */
[[nodiscard]]
bool proven_fs_is_staging_name(proven_u8str_view_t name);

// -------------------------------------------------------------
// Temporary files and directories (RFC-0062)
// -------------------------------------------------------------

/** @brief A temporary file: open to read and write, and its path, which is `alloc`'s. */
typedef struct {
    proven_file_t file;
    proven_u8str_t path;
    bool open;                 /**< `file` is open: from create until discard or keep */
} proven_fs_temp_t;

typedef struct {
    proven_err_t err;
    proven_fs_temp_t value;
} proven_result_fs_temp_t;

/**
 * @brief Make a new file in `dir`, named `prefix` and 13 random characters (`0-9a-v`), and open it.
 *
 * The name is made with the file, exclusively: there is no moment at which another program could
 * put its own file, or a link, at it. On POSIX only the owner may open it; on Windows it takes the
 * access its directory gives to new files, so make it in a directory of the user's own.
 *
 * To replace a file with it, `dir` must be on that file's file system; for a file that will be
 * thrown away, proven_fs_temp_dir says the usual place. It is never removed by itself: discard it
 * or keep it, on every way out. One left by a killed program stays.
 *
 * @param prefix  May be empty; no separator, no NUL, at most 242 bytes (and on Windows none of
 *                `<>:"|?*` and no control character); not one that would make a staging name.
 * @return PROVEN_ERR_INVALID_ARG; PROVEN_ERR_NOT_FOUND for a directory that is not there;
 *         PROVEN_ERR_PERMISSION; PROVEN_ERR_EXISTS after sixteen names that were taken;
 *         PROVEN_ERR_IO, PROVEN_ERR_NOMEM.
 */
[[nodiscard]]
proven_result_fs_temp_t proven_fs_temp_create(proven_allocator_t alloc, proven_u8str_view_t dir, proven_u8str_view_t prefix);

/**
 * @brief Close it (if open), remove it, free its path and zero it: all three, whatever fails.
 *        A zeroed or discarded one is nothing to do. `alloc` is the one it was made with.
 * @return the first failure. A file already renamed away is PROVEN_ERR_NOT_FOUND, or a file of
 *         somebody else's made at the name since: after a rename call proven_fs_temp_forget.
 */
proven_err_t proven_fs_temp_discard(proven_allocator_t alloc, proven_fs_temp_t *temp);

/** @brief Close it and leave it there: `path` is still yours, to rename, or to discard after all.
 * @return what the close said, as proven_fs_close; PROVEN_ERR_INVALID_STATE when it is not open. */
[[nodiscard]]
proven_err_t proven_fs_temp_keep(proven_fs_temp_t *temp);

/** @brief Free the path and zero it, touching no file: after its file was renamed. Closes it if open. */
void proven_fs_temp_forget(proven_allocator_t alloc, proven_fs_temp_t *temp);

/** @brief Make a new directory as proven_fs_temp_create makes a file, owner-only on POSIX. `*path` is
 *         yours to destroy, and the directory yours to remove (proven_fs_rmdir). */
[[nodiscard]]
proven_result_u8str_t proven_fs_temp_dir_create(proven_allocator_t alloc, proven_u8str_view_t dir, proven_u8str_view_t prefix);

/**
 * @brief A new file in `dir` without a name, open to read and write: it is gone when it is closed with
 *        proven_fs_close, or when the program ends, however it ends.
 *
 * Nobody else can open it. On Linux it never has a name; where the file system cannot do that, and on
 * the other POSIX systems, it has one until this call removes it, and a program killed in between
 * leaves it. On Windows it has a name until the close, and is removed by the system. A program started
 * by this one does not get it.
 *
 * @return as proven_fs_temp_create. `scratch` is for the call only.
 */
[[nodiscard]]
proven_result_file_t proven_fs_temp_unnamed(proven_allocator_t scratch, proven_u8str_view_t dir);

/** @brief The usual place for temporary files: TMPDIR if it is set and absolute, else `/tmp`; on
 *         Windows what GetTempPath2 says. Not made, and not checked. */
[[nodiscard]]
proven_result_u8str_t proven_fs_temp_dir(proven_allocator_t alloc);

#endif /* PROVEN_FS_H */
