/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_PLATFORM_SYS_FS_H
#define PROVEN_PLATFORM_SYS_FS_H

#include "proven/types.h"
#include "proven/error.h"
#include "../../platform/proven_sys_io.h"
#include <stdbool.h>
#include <stdint.h>

/**
 * @file proven_sys_fs.h
 * @brief Platform Abstraction Layer for File System syscalls.
 */

typedef struct {
#if defined(_WIN32) || defined(_WIN64)
    void *handle;
#else
    int fd;
#endif
} proven_sys_file_handle_t;

typedef enum {
    PROVEN_SYS_FS_READ   = 1 << 0,
    PROVEN_SYS_FS_WRITE  = 1 << 1,
    PROVEN_SYS_FS_APPEND = 1 << 2,
    PROVEN_SYS_FS_CREATE = 1 << 3,
    PROVEN_SYS_FS_TRUNC  = 1 << 4,
    PROVEN_SYS_FS_CREATE_NEW = 1 << 5,
    /**
     * Create the file owner-only (POSIX mode 0600) instead of the default 0666 & ~umask.
     *
     * Only meaningful together with CREATE or CREATE_NEW, and only for a file this call
     * actually creates: an existing file keeps the mode it already has. It exists because
     * narrowing permissions after creation does not close the window - a descriptor another
     * user opened during it stays open and stays readable. The mode has to be on the
     * creating syscall itself.
     *
     * On Windows this is a no-op, and stays one: copy and atomic-write staging use it, and a
     * Windows destination must keep the ACL it inherits. Do not read a POSIX guarantee into
     * the Windows branch; PROVEN_SYS_FS_OWNER_ONLY is the flag that means it there too.
     */
    PROVEN_SYS_FS_PRIVATE = 1 << 6,
    /**
     * Create the file owner-only on every platform (proven_fs_open's PROVEN_FS_OWNER_ONLY):
     * POSIX 0600 on the creating call, as PRIVATE; Windows a protected DACL that allows the
     * current user and SYSTEM and no one else, with the current user as owner, given to the
     * creating call. Again only for a file this call creates.
     */
    PROVEN_SYS_FS_OWNER_ONLY = 1 << 7,
    /**
     * Open to look at the object, not to wait for it: a FIFO without a writer does not block (POSIX
     * O_NONBLOCK, taken off again once open). The caller looks at the type before it reads. Without
     * READ, Windows asks for the attributes only, which no sharing mode refuses; POSIX opens for reading.
     */
    PROVEN_SYS_FS_PROBE = 1 << 8
} proven_sys_fs_mode_t;

/** @brief Why an open did not happen. The three a caller can actually act on, and everything else. */
typedef enum {
    PROVEN_SYS_FS_OPEN_OK = 0,
    PROVEN_SYS_FS_OPEN_NOT_FOUND,  /**< the name is not there */
    PROVEN_SYS_FS_OPEN_DENIED,     /**< permission refused it */
    PROVEN_SYS_FS_OPEN_BUSY,       /**< something else holds it right now */
    PROVEN_SYS_FS_OPEN_EXISTS,     /**< an exclusive create found the name already there */
    PROVEN_SYS_FS_OPEN_ERROR,      /**< anything else */
    PROVEN_SYS_FS_OPEN_NOT_EMPTY,  /**< a directory to be removed still holds entries */
    PROVEN_SYS_FS_OPEN_CROSS_DEVICE, /**< a link or rename would have to cross file systems */
    PROVEN_SYS_FS_OPEN_IS_LINK,    /**< a link stands at a name the call does not follow (the _at calls) */
    PROVEN_SYS_FS_OPEN_IS_DIR,     /**< a directory where the call wants anything else */
    PROVEN_SYS_FS_OPEN_NOT_DIR,    /**< anything else where the call wants a directory */
    PROVEN_SYS_FS_OPEN_UNSUPPORTED,/**< this system or file system does not do it (a no-replace rename) */
    PROVEN_SYS_FS_OPEN_NO_SPACE,   /**< ENOSPC / EDQUOT / ERROR_DISK_FULL / ERROR_HANDLE_DISK_FULL */
    PROVEN_SYS_FS_OPEN_NOT_LINK,   /**< target exists and is not a symbolic link / reparse link */
    PROVEN_SYS_FS_OPEN_INVALID_ENCODING /**< OS target string cannot be represented cleanly in UTF-8 */
} proven_sys_fs_open_result_t;

/**
 * @brief Open, saying WHY when it fails.
 *
 * "Not there", "you may not", and "not right now" are three different problems with three
 * different answers, and a caller told only that something went wrong can act on none of
 * them. `out_reason` may be NULL.
 */
[[nodiscard]]
proven_sys_file_handle_t proven_sys_fs_open_checked(const char *path, int flags,
                                                    proven_sys_fs_open_result_t *out_reason);

/**
 * @brief A new file without a name in `dir`, owner-only, read and write, not inherited. OPEN_ERROR with
 *        `*unknown` set: this system or file system does not do it, and nothing was made.
 */
[[nodiscard]]
proven_sys_file_handle_t proven_sys_fs_open_nameless(const char *dir, proven_sys_fs_open_result_t *reason, bool *unknown);

/** @brief A new file at `path`, exclusively, as above, removed by the time it is closed: at once on
 *         POSIX, by the system at the close on Windows. */
[[nodiscard]]
proven_sys_file_handle_t proven_sys_fs_open_vanishing(const char *path, proven_sys_fs_open_result_t *reason);

/** @brief Convenience wrapper over proven_sys_fs_open_checked; it cannot say why. */
[[nodiscard]]
proven_sys_file_handle_t proven_sys_fs_open(const char *path, int flags);

/**
 * @brief Closes the handle. Returns false if the OS reported an error.
 *
 * close() is the last chance the filesystem has to tell you a write did not land -
 * NFS, CIFS and quota-enforcing filesystems report exactly that, at exactly this
 * moment, and nowhere else. Discarding it is discarding the report.
 */
[[nodiscard]]
bool proven_sys_fs_close(proven_sys_file_handle_t handle);

/** @brief Closes the handle, distinguishing PROVEN_ERR_NO_SPACE from generic PROVEN_ERR_IO. */
[[nodiscard]]
proven_err_t proven_sys_fs_close_checked(proven_sys_file_handle_t handle);

[[nodiscard]]
proven_sys_result_size_t proven_sys_fs_read(proven_sys_file_handle_t handle, void *buf, size_t size);

[[nodiscard]]
proven_sys_result_size_t proven_sys_fs_write(proven_sys_file_handle_t handle, const void *buf, size_t size);

[[nodiscard]]
proven_sys_result_size_t proven_sys_fs_size(proven_sys_file_handle_t handle);

/** @brief Why a rename did not happen. "No" has more than one meaning and callers need them apart. */
typedef enum {
    PROVEN_SYS_FS_RENAME_OK = 0,
    PROVEN_SYS_FS_RENAME_DENIED,   /**< permission refused it: the target is protected */
    PROVEN_SYS_FS_RENAME_BUSY,     /**< something else holds it open right now */
    PROVEN_SYS_FS_RENAME_NOT_FOUND, /**< the source, or the destination's directory, is not there */
    PROVEN_SYS_FS_RENAME_CROSS_DEVICE, /**< source and destination are on different file systems */
    PROVEN_SYS_FS_RENAME_NO_SPACE,     /**< destination filesystem ran out of space or quota */
    PROVEN_SYS_FS_RENAME_ERROR         /**< anything else */
} proven_sys_fs_rename_result_t;

/**
 * @brief Rename, saying WHY when it fails.
 *
 * A single boolean collapses "you may not" and "not right now" and "the disk is broken"
 * into one answer, and a caller can act on all three differently: ask the user, retry,
 * give up. The two the platforms actually produce here are a protected destination
 * (a read-only file on Windows, a directory without write permission on POSIX) and a
 * destination another process is holding open.
 */
[[nodiscard]]
proven_sys_fs_rename_result_t proven_sys_fs_rename_checked(const char *src, const char *dest);

/**
 * @brief Rename `src` to `dest`, REPLACING `dest` if it already exists.
 *
 * Replacement is required, not incidental: the whole-file atomic writes rename a staging
 * file over their target, and a rename that refuses an existing destination makes the
 * second write to any name fail.
 *
 * Same volume only. On Windows this is MoveFileExW with MOVEFILE_REPLACE_EXISTING and
 * without MOVEFILE_COPY_ALLOWED, so a cross-volume move fails rather than silently
 * degrading into a copy-and-delete that is not atomic. The destination is never deleted
 * first: that would open an interval in which the name does not exist.
 *
 * Not established by any test result here: the behaviour against a read-only destination,
 * ACL and metadata handling, sharing modes, and symlinks. Those are native Windows
 * questions and this workstation has never run a Windows binary.
 */
[[nodiscard]]
bool proven_sys_fs_rename(const char *src, const char *dest);
/* ^ convenience wrapper over proven_sys_fs_rename_checked; it cannot say why. */

/**
 * @brief Remove a name, saying WHY when it fails.
 *
 * Deleting is a DIRECTORY operation, and the two platforms disagree about whether the
 * file's own mode has a say: POSIX unlink never consulted it, Windows DeleteFile refuses a
 * read-only file outright. The library does not paper over that - it reports it, so a
 * caller sees PROVEN_ERR_PERMISSION rather than a bare I/O error and can clear the mark.
 */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_remove_checked(const char *path);

/** @brief Convenience wrapper over proven_sys_fs_remove_checked; it cannot say why. */
[[nodiscard]]
bool proven_sys_fs_remove(const char *path);

/**
 * @brief Create one directory, saying WHY when it fails.
 *
 * EXISTS means the name is taken - by a directory or by anything else; the call does not look.
 * NOT_FOUND means the parent is not there. A caller creating the directories of a path acts on
 * the two in opposite ways, which is why a boolean is not enough here.
 */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_mkdir_checked(const char *path);

/** @brief The same, owner-only on POSIX (0700 on the creating call); on Windows the directory's own. */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_mkdir_private(const char *path);

// Owner-only files and directories (RFC-0070 P2). POSIX: 0600 or 0700 on the creating call, and the
// check is "owned by the effective user, no group or other bit". Windows: a protected DACL allowing
// the process's user and SYSTEM full control (inherited by what is made inside a directory), the user
// as owner; the check is "the owner is the user, there is a DACL, and no allow entry that applies to
// the object gives any access to another SID" - an entry of a type not known here fails the check.
// The security calls are advapi32's, which mingw-w64 links by default and MSVC by a pragma.

/** @brief Make a directory owner-only on the creating call. */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_mkdir_owner_only(const char *path);

/** @brief Narrow an existing file or directory to owner-only: POSIX keeps the owner's bits and
 *         clears the group's and others'; Windows sets the owner and the protected DACL on this one
 *         object (SetFileSecurityW: nothing inside a directory changes). Follows a link at `path`. */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_make_owner_only(const char *path);

/** @brief Whether the open file is owner-only, by the rule above. */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_is_owner_only(proven_sys_file_handle_t handle, bool *out);

/** @brief Whether `path` (a file or a directory; a link at it is followed) is owner-only. */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_path_is_owner_only(const char *path, bool *out);

/** @brief The usual place for temporary files, without a final separator unless it is the root; false
 *         when it does not fit in `cap`. */
[[nodiscard]]
bool proven_sys_fs_temp_dir(char *out, size_t cap, size_t *len);

/** @brief Convenience wrapper over proven_sys_fs_mkdir_checked; it cannot say why. */
[[nodiscard]]
bool proven_sys_fs_mkdir(const char *path);

/**
 * @brief Remove an empty directory, saying WHY when it fails.
 *
 * A directory that is not empty is NOT_EMPTY, never EXISTS: POSIX allows either ENOTEMPTY or
 * EEXIST for it, and the second does not mean here what EXISTS means everywhere else in this enum.
 */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_rmdir_checked(const char *path);

/** @brief Convenience wrapper over proven_sys_fs_rmdir_checked; it cannot say why. */
[[nodiscard]]
bool proven_sys_fs_rmdir(const char *path);

// Directory Iteration PAL
typedef struct {
    void *internal;
} proven_sys_dir_handle_t;

typedef struct {
    /* Borrowed until the next step or close. On platforms supporting
     * dir_open_at the OS name is also a C string suitable for that call. */
    const char *name;
    size_t name_len;
    bool is_dir;
    /* A symlink, a FIFO, a socket or a device is none of the two. Reporting it as a
     * regular file - which is what "not a directory" used to mean here - tells a caller
     * it can open it and read bytes out of it, and a dangling symlink cannot even be
     * opened. */
    bool is_regular;
    /* Reached through a symlink. `is_dir`/`is_regular` describe the TARGET (they follow, so
     * a listing agrees with stat) - but a walker still has to know it was a link, because
     * following one can leave the tree it was asked to walk. */
    bool is_symlink;
    size_t size;
    /* The entry's own identity, as the directory lists it: POSIX d_ino and the directory's st_dev,
     * Windows the file id and the volume serial number. A link's own, while is_dir and is_regular
     * follow it (POSIX). */
    unsigned long long dev;
    unsigned long long ino;
    uint64_t file_size;
    long long mtime;
    unsigned int mtime_ns;
    long long ctime;
    unsigned int ctime_ns;
    long long atime;
    unsigned int atime_ns;
    bool has_times;
    unsigned int attrs;
    unsigned int attrs_supported;
    uint64_t on_disk_bytes;
    bool has_on_disk;
    uint64_t file_id_hi;
    bool obj_id_reliable;
} proven_sys_dir_entry_t;

#define PROVEN_SYS_FS_DIR_OPT_NONE    0u
#define PROVEN_SYS_FS_DIR_OPT_TIMES   (1u << 0)
#define PROVEN_SYS_FS_DIR_OPT_SIZE    (1u << 1)
#define PROVEN_SYS_FS_DIR_OPT_ATTRS   (1u << 2)
#define PROVEN_SYS_FS_DIR_OPT_OBJ_ID  (1u << 3)
#define PROVEN_SYS_FS_DIR_OPT_FOLLOW  (1u << 4)
#define PROVEN_SYS_FS_DIR_OPT_ON_DISK (1u << 5)

/** @brief Open a directory to list it. `*reason` says why not, NOT_DIR for anything that is no directory. */
[[nodiscard]]
proven_sys_dir_handle_t proven_sys_fs_dir_open(const char *path, proven_sys_fs_open_result_t *reason);

/**
 * @brief Open a subdirectory of an already-open directory, by name, WITHOUT following a
 *        symlink - the TOCTOU-safe descent a tree walker needs.
 *
 * `name` is a single path component (no slashes). The open is relative to `parent`'s own
 * file descriptor and refuses to traverse a symlink, so an entry that was a real directory
 * when it was listed and a symlink when it is entered cannot walk you out of the tree:
 * the open simply fails. Returns a NULL handle on any failure, including that one.
 *
 * Only meaningful where proven_sys_fs_dir_supports_open_at() is true (POSIX openat). On a
 * platform without it, the handle is always NULL and the caller must fall back to a
 * by-path open.
 */
[[nodiscard]]
proven_sys_dir_handle_t proven_sys_fs_dir_open_at(proven_sys_dir_handle_t parent, const char *name);

/** @brief True where proven_sys_fs_dir_open_at does a real fd-relative, no-follow open. */
[[nodiscard]]
bool proven_sys_fs_dir_supports_open_at(void);

/**
 * @brief The (dev, ino) of an open directory, from the handle itself - not from a path
 *        that could be swapped under us. Used for the walk's cycle guard.
 */
[[nodiscard]]
bool proven_sys_fs_dir_ids(proven_sys_dir_handle_t handle, unsigned long long *dev, unsigned long long *ino);

void proven_sys_fs_dir_close(proven_sys_dir_handle_t handle);

/**
 * @brief One step of a directory walk, with end-of-directory told apart from failure.
 *
 * @return 1 an entry was produced, 0 the directory ended, -1 the OS failed, 2 an entry is there
 *         but its name is not valid text (Windows: a lone surrogate; `name` is then NULL and
 *         the other fields describe the entry). The next step continues after it. POSIX never
 *         returns 2: it hands back the kernel's bytes, and fs.c checks them.
 *
 * readdir() returns NULL for both "no more entries" and "the read failed", and the
 * only thing that tells them apart is errno. Collapsing the two makes a truncated
 * listing - a directory on a failing disk, an NFS mount that went away - look exactly
 * like a complete one, which is the failure mode a filesystem library exists to prevent.
 */
[[nodiscard]]
int proven_sys_fs_dir_step(proven_sys_dir_handle_t handle, proven_sys_dir_entry_t *out_entry);

/** @brief Single step of a directory walk with explicit PROVEN_SYS_FS_DIR_OPT_* flags. */
[[nodiscard]]
int proven_sys_fs_dir_step_ex(proven_sys_dir_handle_t handle, unsigned int flags, proven_sys_dir_entry_t *out_entry);

/** @brief Convenience wrapper: an entry was produced. Cannot report failure; prefer proven_sys_fs_dir_step. */
[[nodiscard]]
bool proven_sys_fs_dir_next(proven_sys_dir_handle_t handle, proven_sys_dir_entry_t *out_entry);

/** @brief Set permissions by pathname, saying WHY when it fails. */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_chmod_checked(const char *path, unsigned int perms);

/** @brief Convenience wrapper over proven_sys_fs_chmod_checked; it cannot say why. */
[[nodiscard]]
bool proven_sys_fs_chmod(const char *path, unsigned int perms);

/**
 * @brief Set permissions through an OPEN HANDLE rather than by pathname.
 *
 * The pathname form has to resolve the name again, and between the creation and that
 * second resolution the name can come to mean a different file. The handle cannot: it
 * refers to the object that was opened and to nothing else.
 *
 * On Windows this maps the owner-write bit onto the read-only attribute, exactly as the
 * pathname form does. Returns false if the OS reported an error.
 */
[[nodiscard]]
bool proven_sys_fs_fchmod(proven_sys_file_handle_t handle, unsigned int perms);

[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_fchmod_checked(proven_sys_file_handle_t handle, unsigned int perms);

/**
 * @brief Take or release a whole-file advisory lock, saying WHY when it fails.
 *
 * `type` is 0 shared, 1 exclusive, 2 unlock. BUSY is the answer to a request made with
 * `wait == false` while someone else holds a conflicting lock: nothing is wrong, and the
 * caller may ask again.
 */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_lock_checked(proven_sys_file_handle_t handle, int type, bool wait);

/** @brief Convenience wrapper over proven_sys_fs_lock_checked; it cannot say why. */
[[nodiscard]]
bool proven_sys_fs_lock(proven_sys_file_handle_t handle, int type, bool wait);

#define PROVEN_SYS_FS_ATTR_NONE       0u
#define PROVEN_SYS_FS_ATTR_READONLY   (1u << 0)
#define PROVEN_SYS_FS_ATTR_HIDDEN     (1u << 1)
#define PROVEN_SYS_FS_ATTR_SYSTEM     (1u << 2)
#define PROVEN_SYS_FS_ATTR_ARCHIVE    (1u << 3)
#define PROVEN_SYS_FS_ATTR_COMPRESSED (1u << 4)
#define PROVEN_SYS_FS_ATTR_ENCRYPTED  (1u << 5)
#define PROVEN_SYS_FS_ATTR_OFFLINE    (1u << 6)
#define PROVEN_SYS_FS_ATTR_REPARSE    (1u << 7)
#define PROVEN_SYS_FS_ATTR_SPARSE     (1u << 8)
#define PROVEN_SYS_FS_ATTR_ALL        0x1FFu

typedef struct {
    size_t size;
    bool is_dir;
    bool is_regular;
    unsigned int mode;
    long long mtime;          /* seconds, rounded down */
    unsigned int mtime_ns;    /* and the rest */
    unsigned long long dev;
    unsigned long long ino;
    unsigned long long uid;   /* owner id (POSIX st_uid; 0 on Windows) */
    unsigned long long gid;   /* group id (POSIX st_gid; 0 on Windows) */
    long long atime;          /* last access, seconds; and the rest */
    unsigned int atime_ns;
    long long ctime;          /* last change of the file's metadata (POSIX ctime, Windows ChangeTime) */
    unsigned int ctime_ns;
    unsigned long long nlink; /* hard links */
    bool is_link;             /* the name itself is a link (only from a call that does not follow) */
    unsigned int attrs;
    unsigned int attrs_supported;
} proven_sys_fs_stat_t;

/** @brief What a metadata lookup found: the file, nothing, or an error that is not "nothing". */
typedef enum {
    PROVEN_SYS_FS_STAT_OK = 0,
    PROVEN_SYS_FS_STAT_NOT_FOUND,   /**< the name does not exist (ENOENT/ENOTDIR) */
    PROVEN_SYS_FS_STAT_ERROR        /**< the lookup itself failed: permission, I/O, a bad handle */
} proven_sys_fs_stat_result_t;

/**
 * @brief Metadata lookup that distinguishes "no such file" from "could not tell".
 *
 * A boolean answer collapses the two, and a caller that is about to write private bytes
 * needs them apart: a missing target means there is no mode to carry across, while a
 * failed lookup means the caller does not know what it is about to overwrite and must
 * not guess.
 */
[[nodiscard]]
proven_sys_fs_stat_result_t proven_sys_fs_stat_checked(const char *path, proven_sys_fs_stat_t *out_stat);

/** @brief Convenience wrapper: metadata was retrieved. Cannot tell missing from failed. */
[[nodiscard]]
bool proven_sys_fs_stat(const char *path, proven_sys_fs_stat_t *out_stat);

/**
 * @brief Create a hard link, saying WHY when it fails.
 *
 * EXISTS: `newpath` is taken. NOT_FOUND: `oldpath`, or the directory of `newpath`, is not
 * there. A link across file systems is CROSS_DEVICE.
 */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_link_checked(const char *oldpath, const char *newpath);

/** @brief Convenience wrapper over proven_sys_fs_link_checked; it cannot say why. */
[[nodiscard]]
bool proven_sys_fs_link(const char *oldpath, const char *newpath);

[[nodiscard]]
bool proven_sys_fs_symlink(const char *target, const char *linkpath);

/**
 * @brief Create a symbolic link, and say why not.
 *
 * Windows makes two kinds of symlink and must be told which: a link to a directory created as a
 * file link cannot be entered. The kind is decided from the target as the LINK will see it - a
 * relative target is resolved against the link's own directory, never the current directory,
 * which is what a symlink means on every platform. A target that does not exist yet gets a file
 * link. '/' in the target is written as '\', which is the only separator a Windows reparse
 * point resolves. Creating a symlink needs Developer Mode or the symlink privilege there; without
 * either the answer is DENIED, not a bare error.
 */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_symlink_checked(const char *target, const char *linkpath);

// --- A directory handle and calls under it (RFC-0070 P1) ---
//
// `name` is always one component, checked by fs.c before it gets here. Nothing under a handle follows
// a link at `name`: an open or create refuses it (IS_LINK), a stat reports it, a remove or rename acts
// on the link itself. Windows reaches these through ntdll's NtCreateFile and NtSetInformationFile,
// looked up at run time (ntdll is in every process), so a program links nothing new.

typedef struct {
#if defined(_WIN32) || defined(_WIN64)
    void *handle;
#else
    int fd;
#endif
} proven_sys_dirh_t;

/** @brief Open a directory by path; the path's links are followed: the root is the caller's choice. */
[[nodiscard]]
proven_sys_dirh_t proven_sys_fs_dirh_open(const char *path, proven_sys_fs_open_result_t *reason);

/** @brief Open the subdirectory `name` of `dir`, not following a link there. */
[[nodiscard]]
proven_sys_dirh_t proven_sys_fs_dirh_open_at(proven_sys_dirh_t dir, const char *name, proven_sys_fs_open_result_t *reason);

/** @brief Valid: an open directory handle. */
[[nodiscard]]
bool proven_sys_fs_dirh_valid(proven_sys_dirh_t dir);

void proven_sys_fs_dirh_close(proven_sys_dirh_t dir);

/** @brief Open the file `name` of `dir` with proven_sys_fs_mode_t flags; never a link (IS_LINK), never a
 *         directory (IS_DIR). A truncating open truncates only after the name is known to be no link. */
[[nodiscard]]
proven_sys_file_handle_t proven_sys_fs_open_at(proven_sys_dirh_t dir, const char *name, int flags,
                                               proven_sys_fs_open_result_t *reason);

[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_mkdir_at(proven_sys_dirh_t dir, const char *name, bool owner_only);

/** @brief Remove `name`: a file or a link when `is_dir` is false (IS_DIR for a directory), an empty
 *         directory when true (NOT_DIR for anything else, a link included; NOT_EMPTY). */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_remove_at(proven_sys_dirh_t dir, const char *name, bool is_dir);

/** @brief Rename `from_name` of `from` to `to_name` of `to`. Without `replace` a taken name is EXISTS,
 *         decided by the system in the one call; where POSIX has no such call, by a hard link and
 *         then the first name's removal; where that cannot be either (a directory), UNSUPPORTED. */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_rename_at(proven_sys_dirh_t from, const char *from_name,
                                                    proven_sys_dirh_t to, const char *to_name, bool replace);

/** @brief Stat `name` of `dir` without following it (is_link says when it is one). */
[[nodiscard]]
proven_sys_fs_stat_result_t proven_sys_fs_stat_at(proven_sys_dirh_t dir, const char *name, proven_sys_fs_stat_t *out);

[[nodiscard]]
bool proven_sys_fs_fstat(proven_sys_file_handle_t file, proven_sys_fs_stat_t *out);

[[nodiscard]]
bool proven_sys_fs_dirh_stat(proven_sys_dirh_t dir, proven_sys_fs_stat_t *out);

/** @brief The times of an open file. A `*_ns` of PROVEN_SYS_FS_TIME_KEEP leaves that time as it is. */
#define PROVEN_SYS_FS_TIME_KEEP 0xFFFFFFFFu
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_set_times(proven_sys_file_handle_t file, long long atime, unsigned int atime_ns,
                                                    long long mtime, unsigned int mtime_ns);

/** @brief The times of `name` of `dir` - of a link itself, never of what it points to. */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_set_times_at(proven_sys_dirh_t dir, const char *name, long long atime,
                                                       unsigned int atime_ns, long long mtime, unsigned int mtime_ns);

/** @brief An iterator over what `dir` holds, from its own position (a fresh open, not a shared one). */
[[nodiscard]]
proven_sys_dir_handle_t proven_sys_fs_dir_open_dirh(proven_sys_dirh_t dir);

/**
 * @brief The name on disk of an open file, as an absolute path in UTF-8, into `out` without a terminator.
 * @return the byte count - more than `cap` means call again with more room -
 *         or 0 when the system cannot say (*unsupported set when it never can).
 */
[[nodiscard]]
size_t proven_sys_fs_final_name(proven_sys_file_handle_t file, char *out, size_t cap, bool *unsupported);

#define PROVEN_SYS_FS_STATFS_NONE              0u
#define PROVEN_SYS_FS_STATFS_READ_ONLY         (1u << 0)
#define PROVEN_SYS_FS_STATFS_CASE_SENSITIVE    (1u << 1)
#define PROVEN_SYS_FS_STATFS_REMOTE            (1u << 2)
#define PROVEN_SYS_FS_STATFS_SUPPORTS_FILE_IDS (1u << 3)
#define PROVEN_SYS_FS_STATFS_SUPPORTS_SYMLINKS (1u << 4)
#define PROVEN_SYS_FS_STATFS_SUPPORTS_PERMS    (1u << 5)

typedef struct {
    uint64_t total_bytes;
    uint64_t free_bytes;
    uint64_t avail_bytes;
    uint64_t block_size;
    uint32_t max_name_bytes;
    uint32_t flags;
} proven_sys_fs_statfs_t;

/**
 * @brief Make the link `name` of `from` again as `new_name` in `to`, never following it.
 *
 * `target` is the link's text (proven_sys_fs_readlink_at). POSIX: a symbolic link with that text.
 * Windows: a junction as a junction with the same data, which needs no privilege; a symbolic link of
 * the same kind (file or directory) at `new_path`, the full path of `new_name`, which needs Developer
 * Mode or the privilege. DENIED or UNSUPPORTED: the system or the file system makes none here.
 */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_copy_link_at(proven_sys_dirh_t from, const char *name, const char *target,
                                                       proven_sys_dirh_t to, const char *new_name, const char *new_path);

[[nodiscard]]
size_t proven_sys_fs_readlink_at(proven_sys_dirh_t dir, const char *name, char *out, size_t cap,
                                 proven_sys_fs_open_result_t *reason);

[[nodiscard]]
size_t proven_sys_fs_readlink(const char *path, char *out, size_t cap,
                              proven_sys_fs_open_result_t *reason);

[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_chmod_at(proven_sys_dirh_t dir, const char *name, unsigned int perms);

[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_set_attrs(proven_sys_file_handle_t handle,
                                                    unsigned int mask, unsigned int values);

[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_set_attrs_at(proven_sys_dirh_t dir, const char *name,
                                                       unsigned int mask, unsigned int values);

[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_statfs_dirh(proven_sys_dirh_t dir, proven_sys_fs_statfs_t *out);

[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_statfs_file(proven_sys_file_handle_t handle, proven_sys_fs_statfs_t *out);

[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_statfs(const char *path, proven_sys_fs_statfs_t *out);

[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_make_owner_only_at(proven_sys_dirh_t dir, const char *name);

[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_is_owner_only_at(proven_sys_dirh_t dir, const char *name, bool *out);

[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_is_owner_only_dirh(proven_sys_dirh_t dir, bool *out);

typedef struct {
    uint64_t volume_id;
    uint64_t file_id_lo;
    uint64_t file_id_hi;
    uint64_t nlink;
    bool     reliable;
} proven_sys_fs_obj_id_t;

[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_obj_id_file(proven_sys_file_handle_t file, proven_sys_fs_obj_id_t *out);

[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_obj_id_dirh(proven_sys_dirh_t dir, proven_sys_fs_obj_id_t *out);

[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_obj_id_path(const char *path, proven_sys_fs_obj_id_t *out);

[[nodiscard]]
proven_sys_dirh_t proven_sys_fs_dirh_dup(proven_sys_dirh_t dir, proven_sys_fs_open_result_t *reason);

[[nodiscard]]
size_t proven_sys_fs_dirh_final_name(proven_sys_dirh_t dir, char *out, size_t cap, bool *unsupported);

[[nodiscard]]
proven_sys_dirh_t proven_sys_fs_dirh_open_at_ex(proven_sys_dirh_t dir, const char *name, bool follow_symlinks,
                                                bool allow_non_link_reparse, proven_sys_fs_open_result_t *reason);

[[nodiscard]]
proven_sys_file_handle_t proven_sys_fs_open_at_ex(proven_sys_dirh_t dir, const char *name, int flags,
                                                   bool follow_symlinks, bool allow_non_link_reparse,
                                                   proven_sys_fs_open_result_t *reason);

/* --- OS Discovery, Remote Predicate, Absolute Path & On-Disk Size (RFC-0078 Phase 3) --- */

typedef enum {
    PROVEN_SYS_FS_ROOT_UNKNOWN = 0,
    PROVEN_SYS_FS_ROOT_FIXED,
    PROVEN_SYS_FS_ROOT_REMOVABLE,
    PROVEN_SYS_FS_ROOT_REMOTE,
    PROVEN_SYS_FS_ROOT_OPTICAL,
    PROVEN_SYS_FS_ROOT_RAM,
    PROVEN_SYS_FS_ROOT_POSIX_MOUNT
} proven_sys_fs_root_kind_t;

typedef struct {
    const char              *path;
    size_t                   path_len;
    const char              *label;
    size_t                   label_len;
    proven_sys_fs_root_kind_t kind;
    bool                     writable;
} proven_sys_fs_root_entry_t;

typedef bool (*proven_sys_fs_root_cb_t)(void *ctx, const proven_sys_fs_root_entry_t *entry);

[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_roots(proven_sys_fs_root_cb_t cb, void *ctx);

typedef enum {
    PROVEN_SYS_FS_KNOWN_HOME = 0,
    PROVEN_SYS_FS_KNOWN_DESKTOP,
    PROVEN_SYS_FS_KNOWN_DOCUMENTS,
    PROVEN_SYS_FS_KNOWN_DOWNLOADS,
    PROVEN_SYS_FS_KNOWN_PICTURES,
    PROVEN_SYS_FS_KNOWN_VIDEOS,
    PROVEN_SYS_FS_KNOWN_MUSIC,
    PROVEN_SYS_FS_KNOWN_CONFIG,
    PROVEN_SYS_FS_KNOWN_DATA,
    PROVEN_SYS_FS_KNOWN_CACHE,
    PROVEN_SYS_FS_KNOWN_TEMP
} proven_sys_fs_known_dir_t;

[[nodiscard]]
size_t proven_sys_fs_known_dir(proven_sys_fs_known_dir_t kind, char *out, size_t cap,
                               proven_sys_fs_open_result_t *reason);

[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_is_remote(const char *path, bool *out_remote);

[[nodiscard]]
size_t proven_sys_fs_absolute(const char *path, char *out, size_t cap,
                              proven_sys_fs_open_result_t *reason);

[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_on_disk_size(const char *path, uint64_t *out_bytes);

// --- File operations (RFC-0078 phase 4, proven/fs_ops.h) ---

/**
 * Copy up to `max` bytes from `in`'s position to `out`'s position inside the kernel (Linux
 * copy_file_range), advancing both. `*copied` 0 with OK is the end of `in`. UNSUPPORTED where
 * the system or this pair of file systems cannot, and then the caller copies through user space.
 */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_copy_range(proven_sys_file_handle_t in, proven_sys_file_handle_t out,
                                                     size_t max, size_t *copied);

/** Asked during a native copy with the bytes copied so far (every stream); false cancels it. */
typedef bool (*proven_sys_fs_copy_progress_fn)(void *ctx, uint64_t copied);

/**
 * Windows: CopyFileExW from the file `in` is open on to the new file `name` in `dir`, refused when
 * `name` exists (COPY_FILE_FAIL_IF_EXISTS) - alternate streams, attributes and a server-side copy
 * kept. Both paths come from the open handles (GetFinalPathNameByHandleW); the call reopens them by
 * name, so it is meant for callers that were given paths. A cancel from `progress` returns ERROR
 * with `*cancelled` set and nothing left at `name`. UNSUPPORTED where the handles have no path the
 * call can use or the file system refuses the copy before writing (the caller copies itself), and
 * everywhere but Windows.
 */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_copy_native(proven_sys_file_handle_t in, proven_sys_dirh_t dir,
                                                      const char *name, proven_sys_fs_copy_progress_fn progress,
                                                      void *ctx, bool *cancelled);

/**
 * Windows ReplaceFileW(target, replacement, backup): afterwards `target` holds the replacement and
 * `backup` the old target. A failure that left the old target under `backup` is rolled back here.
 * UNSUPPORTED elsewhere (the caller links and renames).
 */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_replace_keeping(const char *target, const char *replacement,
                                                          const char *backup);

/** Windows: whether the shell keeps a Recycle Bin for `path` (a fixed drive). UNSUPPORTED elsewhere. */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_trash_supported(const char *path, bool *out);

/** Windows: send `path` to the Recycle Bin with no UI (IFileOperation, loaded at run time); UNSUPPORTED, the item
 *  left in place, where it would be deleted for good instead. A path the shell cannot take as it is goes by its
 *  8.3 form or, with `allow_rename`, after one rename on its volume (else UNSUPPORTED); when the bin then refuses
 *  and the rename back fails, the result is ERROR and `left_at` (may be NULL) holds where the item is now.
 *  UNSUPPORTED elsewhere. */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_trash_path(const char *path, bool allow_rename, char *left_at, size_t left_cap);

/** Windows: proven_sys_fs_trash_path for `n` paths, the ones the shell takes as they are in as few shell runs as
 *  it takes; `res[i]` is each one's result. One that needs a rename is not tried: `literal[i]` is set, and the
 *  caller sends it alone. Elsewhere every `res[i]` is UNSUPPORTED. */
void proven_sys_fs_trash_paths(const char *const *paths, size_t n, proven_sys_fs_open_result_t *res, bool *literal);

/** The local time now as "YYYY-MM-DDThh:mm:ss" (19 bytes and a NUL) - a trash entry's DeletionDate. */
[[nodiscard]]
bool proven_sys_fs_local_time_text(char out[20]);

/** POSIX: the effective user id, the `$uid` of a freedesktop.org trash at a mount point. false on Windows. */
[[nodiscard]]
bool proven_sys_fs_user_id(unsigned long long *out);

/** POSIX: whether the caller may create and remove names in the open directory `dir`
 *  (faccessat W_OK|X_OK with the effective ids; false on a read-only mount). false on Windows. */
[[nodiscard]]
bool proven_sys_fs_dirh_writable(proven_sys_dirh_t dir);

/**
 * A second name `to_name` in `to` for the entry `from_name` in `from`, neither followed (POSIX
 * linkat). UNSUPPORTED on Windows and where the file system has no hard links.
 */
[[nodiscard]]
proven_sys_fs_open_result_t proven_sys_fs_link_at(proven_sys_dirh_t from, const char *from_name,
                                                  proven_sys_dirh_t to, const char *to_name);

// --- Memory Mapping PAL ---
typedef struct {
    void *ptr;
    void *internal_handle; // Map HANDLE for Win32, dummy for POSIX
} proven_sys_mmap_res_t;

/**
 * @param prot 1: Read, 2: Write, 4: Exec
 * @param flags 1: Private, 2: Shared
 */
[[nodiscard]]
proven_sys_mmap_res_t proven_sys_fs_create(proven_sys_file_handle_t handle, size_t offset, size_t size, int prot, int flags);

/**
 * @brief Returns the required file offset granularity for memory mapping on the current platform.
 */
[[nodiscard]]
size_t proven_sys_fs_mmap_offset_granularity(void);

[[nodiscard]]
bool proven_sys_fs_destroy(void *ptr, size_t size, void *internal_handle);

[[nodiscard]]
bool proven_sys_fs_sync(void *ptr, size_t size);

#if defined(_WIN32) || defined(_WIN64)
/** @brief `path` (UTF-8) as an absolute UTF-16 path, with the long-path prefix when it needs one. NULL when it
 *         cannot be converted or memory is out. HeapFree on the process heap frees it. */
wchar_t *proven_sys_fs_win_path(const char *path);
#endif

#endif /* PROVEN_PLATFORM_SYS_FS_H */
