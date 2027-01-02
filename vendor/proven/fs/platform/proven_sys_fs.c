/* SPDX-License-Identifier: MIT */
/* proven_sys_fs.h on POSIX systems; proven_sys_fs_win.c is the same on Windows. */
#if !defined(_WIN32) && !defined(_WIN64)
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE                    /* O_TMPFILE */
#endif
#if defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ < 8 && !defined(_FILE_OFFSET_BITS)
#define _FILE_OFFSET_BITS 64           /* off_t of 64 bits on 32-bit systems too */
#endif
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE               /* st_mtimespec */
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "proven_sys_fs.h"
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <time.h>
#include <pwd.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <limits.h>
#if defined(__linux__)
#include <sys/syscall.h>
#include <sys/vfs.h>
#elif defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
#include <sys/param.h>
#include <sys/mount.h>
#endif

/* A directory iterator: the stream, and its directory's device, which every entry it lists shares
 * (read once at the open, not once per entry). */
typedef struct { DIR *d; unsigned long long dev; bool reliable; } posix_dir_t;

static proven_sys_dir_handle_t posix_dir_wrap(DIR *d) {
    if (!d) return (proven_sys_dir_handle_t){ .internal = NULL };
    posix_dir_t *pd = malloc(sizeof *pd);
    if (!pd) { closedir(d); errno = ENOMEM; return (proven_sys_dir_handle_t){ .internal = NULL }; }
    struct stat st;
    int dfd = dirfd(d);
    pd->d = d;
    pd->dev = (dfd >= 0 && fstat(dfd, &st) == 0) ? (unsigned long long)st.st_dev : 0;
    pd->reliable = true;
#if defined(__linux__)
    if (dfd >= 0) {
        struct statfs sfs;
        if (fstatfs(dfd, &sfs) == 0) {
            unsigned long long ft = (unsigned long long)sfs.f_type;
            if (ft == 0x4D44ULL || ft == 0x2011BAB0ULL) pd->reliable = false;
        }
    }
#endif
    return (proven_sys_dir_handle_t){ .internal = pd };
}
#define POSIX_DIR(h) (((posix_dir_t *)(h).internal)->d)

static void posix_fill_entry_attrs(const struct stat *st, bool is_link, unsigned int *out_attrs,
                                   unsigned int *out_supported) {
    unsigned int a = 0u;
    unsigned int sup = PROVEN_SYS_FS_ATTR_READONLY;
    if (!is_link && (st->st_mode & 0200u) == 0u) a |= PROVEN_SYS_FS_ATTR_READONLY;
#if (defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)) && defined(UF_HIDDEN)
    sup |= PROVEN_SYS_FS_ATTR_HIDDEN;
    if (st->st_flags & UF_HIDDEN) a |= PROVEN_SYS_FS_ATTR_HIDDEN;
#endif
    *out_attrs = a;
    *out_supported = sup;
}

// Internal helper for UTF-8 to Wide conversion on Windows

/* Why an open failed, from the system's number. */
static bool posix_no_space(int e) {
    return e == ENOSPC || e == EDQUOT;
}

static proven_sys_fs_open_result_t open_reason(int e) {
    if (e == ENOENT || e == ENOTDIR) return PROVEN_SYS_FS_OPEN_NOT_FOUND;
    if (e == EACCES || e == EPERM || e == EROFS) return PROVEN_SYS_FS_OPEN_DENIED;
    if (e == EBUSY || e == ETXTBSY) return PROVEN_SYS_FS_OPEN_BUSY;
    if (e == EEXIST) return PROVEN_SYS_FS_OPEN_EXISTS;
    if (posix_no_space(e)) return PROVEN_SYS_FS_OPEN_NO_SPACE;
    return PROVEN_SYS_FS_OPEN_ERROR;
}

/* After PROVEN_SYS_FS_PROBE: reads and writes on `fd` wait again, as on any other. */
static void posix_blocking(int fd) {
    const int fl = fcntl(fd, F_GETFL);
    if (fl >= 0) (void)fcntl(fd, F_SETFL, fl & ~O_NONBLOCK);
}

proven_sys_file_handle_t proven_sys_fs_open_checked(const char *path, int flags,
                                                    proven_sys_fs_open_result_t *out_reason) {
    proven_sys_fs_open_result_t reason = PROVEN_SYS_FS_OPEN_OK;
    if (!path) {
        if (out_reason) *out_reason = PROVEN_SYS_FS_OPEN_ERROR;
        return (proven_sys_file_handle_t){ .fd = -1 };
    }
    int o_flags = 0;
    const bool wants_read = (flags & PROVEN_SYS_FS_READ) != 0;
    const bool wants_write = (flags & (PROVEN_SYS_FS_WRITE | PROVEN_SYS_FS_APPEND)) != 0;
    if (wants_read && wants_write) {
        o_flags = O_RDWR;
    } else if (wants_write) {
        o_flags = O_WRONLY;
    } else {
        o_flags = O_RDONLY;
    }

    if (flags & PROVEN_SYS_FS_APPEND) o_flags |= O_APPEND;
    if (flags & PROVEN_SYS_FS_CREATE_NEW) o_flags |= O_CREAT | O_EXCL;
    else if (flags & PROVEN_SYS_FS_CREATE) o_flags |= O_CREAT;
    
    if (flags & PROVEN_SYS_FS_TRUNC)  o_flags |= O_TRUNC;
    if (flags & PROVEN_SYS_FS_PROBE)  o_flags |= O_NONBLOCK;
    o_flags |= O_CLOEXEC;                             /* as a Windows handle: no child inherits it */

    /* The mode argument only matters when this call CREATES the file. PRIVATE means the
     * file is owner-only from its first instant - not created wide and narrowed after,
     * which leaves a window a descriptor can be opened in and never closes again. */
    const int create_mode = (flags & (PROVEN_SYS_FS_PRIVATE | PROVEN_SYS_FS_OWNER_ONLY)) ? 0600 : 0666;
    int fd = open(path, o_flags, create_mode);
    if (fd < 0) {
        reason = open_reason(errno);
        if (out_reason) *out_reason = reason;
        return (proven_sys_file_handle_t){ .fd = -1 };
    }
    if (flags & PROVEN_SYS_FS_PROBE) posix_blocking(fd);
    if (out_reason) *out_reason = PROVEN_SYS_FS_OPEN_OK;
    return (proven_sys_file_handle_t){ .fd = fd };
}

proven_sys_file_handle_t proven_sys_fs_open_nameless(const char *dir, proven_sys_fs_open_result_t *reason, bool *unknown) {
    *unknown = true;
    *reason = PROVEN_SYS_FS_OPEN_ERROR;
#if defined(O_TMPFILE)
    /* O_EXCL: it can never be linked into the file system. */
    const int fd = open(dir, O_TMPFILE | O_RDWR | O_EXCL | O_CLOEXEC, 0600);
    if (fd >= 0) {
        *unknown = false;
        *reason = PROVEN_SYS_FS_OPEN_OK;
        return (proven_sys_file_handle_t){ .fd = fd };
    }
    /* EOPNOTSUPP: the file system; EISDIR, ENOENT or EINVAL: a kernel from before it. The other way, which
     * is tried then, says what else it may be. */
    if (errno != EOPNOTSUPP && errno != EISDIR && errno != EINVAL && errno != ENOENT) {
        *unknown = false;
        *reason = open_reason(errno);
    }
#else
    (void)dir;
#endif
    return (proven_sys_file_handle_t){ .fd = -1 };
}

proven_sys_file_handle_t proven_sys_fs_open_vanishing(const char *path, proven_sys_fs_open_result_t *reason) {
    *reason = PROVEN_SYS_FS_OPEN_ERROR;
    const int fd = open(path, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) {
        *reason = open_reason(errno);
        return (proven_sys_file_handle_t){ .fd = -1 };
    }
    if (unlink(path) != 0) {
        *reason = open_reason(errno);
        if (*reason == PROVEN_SYS_FS_OPEN_EXISTS) *reason = PROVEN_SYS_FS_OPEN_ERROR;
        (void)close(fd);
        return (proven_sys_file_handle_t){ .fd = -1 };
    }
    *reason = PROVEN_SYS_FS_OPEN_OK;
    return (proven_sys_file_handle_t){ .fd = fd };
}

proven_sys_file_handle_t proven_sys_fs_open(const char *path, int flags) {
    return proven_sys_fs_open_checked(path, flags, NULL);
}

proven_err_t proven_sys_fs_close_checked(proven_sys_file_handle_t handle) {
    if (handle.fd < 0) return PROVEN_ERR_INVALID_ARG;
    /* EINTR on close: on Linux the descriptor is closed anyway, and retrying could close
     * a descriptor another thread has just been given. Treat it as closed. */
    if (close(handle.fd) != 0) {
        if (errno == EINTR) return PROVEN_OK;
        return posix_no_space(errno) ? PROVEN_ERR_NO_SPACE : PROVEN_ERR_IO;
    }
    return PROVEN_OK;
}

bool proven_sys_fs_close(proven_sys_file_handle_t handle) {
    return proven_sys_fs_close_checked(handle) == PROVEN_OK;
}

proven_sys_result_size_t proven_sys_fs_read(proven_sys_file_handle_t handle, void *buf, size_t size) {
    if (handle.fd < 0) return (proven_sys_result_size_t){ PROVEN_ERR_INVALID_ARG, 0 };
    if (size > 0 && !buf) return (proven_sys_result_size_t){ PROVEN_ERR_INVALID_ARG, 0 };
    if (size == 0) return (proven_sys_result_size_t){ PROVEN_OK, 0 };

    int fd = handle.fd;
    size_t to_read = (size > 0x7FFFFFFF) ? 0x7FFFFFFF : size;
    ssize_t r;
    do {
        r = read(fd, buf, to_read);
    } while (r < 0 && errno == EINTR);
    
    if (r < 0) return (proven_sys_result_size_t){ PROVEN_ERR_IO, 0 };
    if (r == 0) return (proven_sys_result_size_t){ PROVEN_ERR_EOF, 0 };
    return (proven_sys_result_size_t){ PROVEN_OK, (size_t)r };
}

proven_sys_result_size_t proven_sys_fs_write(proven_sys_file_handle_t handle, const void *buf, size_t size) {
    if (handle.fd < 0) return (proven_sys_result_size_t){ PROVEN_ERR_INVALID_ARG, 0 };
    if (size > 0 && !buf) return (proven_sys_result_size_t){ PROVEN_ERR_INVALID_ARG, 0 };
    if (size == 0) return (proven_sys_result_size_t){ PROVEN_OK, 0 };

    int fd = handle.fd;
    size_t to_write = (size_t)((size > 0x7FFFFFFF) ? 0x7FFFFFFF : size);
    ssize_t r;
    do {
        r = write(fd, buf, to_write);
    } while (r < 0 && errno == EINTR);
    
    if (r < 0) return (proven_sys_result_size_t){ posix_no_space(errno) ? PROVEN_ERR_NO_SPACE : PROVEN_ERR_IO, 0 };
    if (r == 0) return (proven_sys_result_size_t){ PROVEN_ERR_IO, 0 };
    return (proven_sys_result_size_t){ PROVEN_OK, (size_t)r };
}

proven_sys_result_size_t proven_sys_fs_size(proven_sys_file_handle_t handle) {
    if (handle.fd < 0) return (proven_sys_result_size_t){ PROVEN_ERR_INVALID_ARG, 0 };
    struct stat st;
    if (fstat(handle.fd, &st) == 0) {
        if (!S_ISREG(st.st_mode)) return (proven_sys_result_size_t){ PROVEN_OK, 0 };
        if (st.st_size < 0) return (proven_sys_result_size_t){ PROVEN_ERR_IO, 0 };
        if ((uintmax_t)st.st_size > (uintmax_t)PROVEN_SIZE_MAX) return (proven_sys_result_size_t){ PROVEN_ERR_OVERFLOW, 0 };
        return (proven_sys_result_size_t){ PROVEN_OK, (size_t)st.st_size };
    }
    return (proven_sys_result_size_t){ PROVEN_ERR_IO, 0 };
}

proven_sys_fs_rename_result_t proven_sys_fs_rename_checked(const char *src, const char *dest) {
    if (rename(src, dest) == 0) return PROVEN_SYS_FS_RENAME_OK;
    /* POSIX refuses on the DIRECTORY's permissions, not the file's - replacing a
     * read-only file is ordinary here and does not reach this branch at all. */
    if (errno == EACCES || errno == EPERM || errno == EROFS) return PROVEN_SYS_FS_RENAME_DENIED;
    if (errno == EBUSY || errno == ETXTBSY) return PROVEN_SYS_FS_RENAME_BUSY;
    if (errno == ENOENT || errno == ENOTDIR) return PROVEN_SYS_FS_RENAME_NOT_FOUND;
    if (errno == EXDEV) return PROVEN_SYS_FS_RENAME_CROSS_DEVICE;
    if (posix_no_space(errno)) return PROVEN_SYS_FS_RENAME_NO_SPACE;
    return PROVEN_SYS_FS_RENAME_ERROR;
}

bool proven_sys_fs_rename(const char *src, const char *dest) {
    return proven_sys_fs_rename_checked(src, dest) == PROVEN_SYS_FS_RENAME_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_remove_checked(const char *path) {
    if (remove(path) == 0) return PROVEN_SYS_FS_OPEN_OK;
    /* A directory that still holds entries: ENOTEMPTY, or EEXIST where POSIX allows it. */
    if (errno == ENOTEMPTY || errno == EEXIST) return PROVEN_SYS_FS_OPEN_NOT_EMPTY;
    if (errno == ENOENT || errno == ENOTDIR) return PROVEN_SYS_FS_OPEN_NOT_FOUND;
    if (errno == EACCES || errno == EPERM || errno == EROFS) return PROVEN_SYS_FS_OPEN_DENIED;
    if (errno == EBUSY || errno == ETXTBSY) return PROVEN_SYS_FS_OPEN_BUSY;
    return PROVEN_SYS_FS_OPEN_ERROR;
}

bool proven_sys_fs_remove(const char *path) {
    return proven_sys_fs_remove_checked(path) == PROVEN_SYS_FS_OPEN_OK;
}

/*
 * Why a path call was refused. The codes are the ones a caller can act on; everything else is
 * ERROR. EXISTS is in the list for the calls that create a name (mkdir, link) - a call for
 * which the platform's "exists" means something else must take it out before coming here.
 */
static proven_sys_fs_open_result_t path_refusal(int e) {
    if (e == ENOENT || e == ENOTDIR) return PROVEN_SYS_FS_OPEN_NOT_FOUND;
    if (e == EACCES || e == EPERM || e == EROFS) return PROVEN_SYS_FS_OPEN_DENIED;
    if (e == EBUSY || e == ETXTBSY) return PROVEN_SYS_FS_OPEN_BUSY;
    if (e == EEXIST) return PROVEN_SYS_FS_OPEN_EXISTS;
    if (e == ENOTEMPTY) return PROVEN_SYS_FS_OPEN_NOT_EMPTY;
    if (e == EXDEV) return PROVEN_SYS_FS_OPEN_CROSS_DEVICE;
    if (posix_no_space(e)) return PROVEN_SYS_FS_OPEN_NO_SPACE;
    return PROVEN_SYS_FS_OPEN_ERROR;
}

proven_sys_fs_open_result_t proven_sys_fs_mkdir_checked(const char *path) {
    if (mkdir(path, 0755) == 0) return PROVEN_SYS_FS_OPEN_OK;
    return path_refusal(errno);
}

proven_sys_fs_open_result_t proven_sys_fs_mkdir_private(const char *path) {
    if (mkdir(path, 0700) == 0) return PROVEN_SYS_FS_OPEN_OK;
    return path_refusal(errno);
}

proven_sys_fs_open_result_t proven_sys_fs_mkdir_owner_only(const char *path) {
    if (mkdir(path, 0700) == 0) return PROVEN_SYS_FS_OPEN_OK;
    return path_refusal(errno);
}

proven_sys_fs_open_result_t proven_sys_fs_make_owner_only(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) return open_reason(errno);
    if (chmod(path, st.st_mode & 0700) != 0) return open_reason(errno);
    return PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_is_owner_only(proven_sys_file_handle_t handle, bool *out) {
    *out = false;
    struct stat st;
    if (fstat(handle.fd, &st) != 0) return open_reason(errno);
    *out = st.st_uid == geteuid() && (st.st_mode & 077) == 0;
    return PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_path_is_owner_only(const char *path, bool *out) {
    *out = false;
    struct stat st;
    if (stat(path, &st) != 0) return open_reason(errno);
    *out = st.st_uid == geteuid() && (st.st_mode & 077) == 0;
    return PROVEN_SYS_FS_OPEN_OK;
}

bool proven_sys_fs_temp_dir(char *out, size_t cap, size_t *len) {
    const char *d = getenv("TMPDIR");
    if (!d || d[0] != '/') d = "/tmp";
    size_t n = strlen(d);
    while (n > 1 && d[n - 1] == '/') --n;
    if (n > cap) return false;
    memcpy(out, d, n);
    *len = n;
    return true;
}

bool proven_sys_fs_mkdir(const char *path) {
    return proven_sys_fs_mkdir_checked(path) == PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_rmdir_checked(const char *path) {
    if (rmdir(path) == 0) return PROVEN_SYS_FS_OPEN_OK;
    /* POSIX lets a directory that is not empty answer EEXIST instead of ENOTEMPTY. */
    if (errno == EEXIST) return PROVEN_SYS_FS_OPEN_NOT_EMPTY;
    return path_refusal(errno);
}

bool proven_sys_fs_rmdir(const char *path) {
    return proven_sys_fs_rmdir_checked(path) == PROVEN_SYS_FS_OPEN_OK;
}

/* Why a directory was not opened. ENOTDIR is also a file in the middle of the path: ask. */
static proven_sys_fs_open_result_t dir_refusal(const char *path, int e) {
    struct stat st;
    if (e == ENOTDIR && stat(path, &st) == 0 && !S_ISDIR(st.st_mode)) return PROVEN_SYS_FS_OPEN_NOT_DIR;
    return open_reason(e);
}

proven_sys_dir_handle_t proven_sys_fs_dir_open(const char *path, proven_sys_fs_open_result_t *reason) {
    const proven_sys_dir_handle_t h = posix_dir_wrap(opendir(path));
    *reason = h.internal ? PROVEN_SYS_FS_OPEN_OK : dir_refusal(path, errno);
    return h;
}

proven_sys_dir_handle_t proven_sys_fs_dir_open_at(proven_sys_dir_handle_t parent, const char *name) {
    if (!parent.internal || !name) return (proven_sys_dir_handle_t){ .internal = NULL };
    int pfd = dirfd(POSIX_DIR(parent));
    if (pfd < 0) return (proven_sys_dir_handle_t){ .internal = NULL };

    /* O_NOFOLLOW is the whole point: if `name` is a symlink now (whatever it was when it
     * was listed), the open fails rather than following it out of the tree. */
    int fd = openat(pfd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return (proven_sys_dir_handle_t){ .internal = NULL };

    DIR *d = fdopendir(fd);
    if (!d) { close(fd); return (proven_sys_dir_handle_t){ .internal = NULL }; }
    return posix_dir_wrap(d);
}

bool proven_sys_fs_dir_supports_open_at(void) {
    return true;
}

bool proven_sys_fs_dir_ids(proven_sys_dir_handle_t handle, unsigned long long *dev, unsigned long long *ino) {
    if (!handle.internal) return false;
    int fd = dirfd(POSIX_DIR(handle));
    if (fd < 0) return false;
    struct stat st;
    if (fstat(fd, &st) != 0) return false;
    if (dev) *dev = (unsigned long long)st.st_dev;
    if (ino) *ino = (unsigned long long)st.st_ino;
    return true;
}

void proven_sys_fs_dir_close(proven_sys_dir_handle_t handle) {
    if (!handle.internal) return;
    closedir(POSIX_DIR(handle));
    free(handle.internal);
}

int proven_sys_fs_dir_step_ex(proven_sys_dir_handle_t handle, unsigned int flags, proven_sys_dir_entry_t *out_entry) {
    if (!handle.internal || !out_entry) return -1;
    DIR *d = POSIX_DIR(handle);
    const posix_dir_t *pd = (const posix_dir_t *)handle.internal;
    const unsigned long long dir_dev = pd->dev;
    const bool need_stat = (flags & (PROVEN_SYS_FS_DIR_OPT_TIMES | PROVEN_SYS_FS_DIR_OPT_ATTRS | PROVEN_SYS_FS_DIR_OPT_ON_DISK)) != 0u;
    const bool want_size = (flags & PROVEN_SYS_FS_DIR_OPT_SIZE) != 0u;
    const bool follow = (flags & PROVEN_SYS_FS_DIR_OPT_FOLLOW) != 0u;
    struct dirent *entry;
    /* readdir() returns NULL for both end-of-directory and failure. errno is the only
     * thing that tells them apart, and it is only meaningful if we clear it first. */
    errno = 0;
    while ((entry = readdir(d)) != NULL) {
        if (entry->d_name[0] == '.') {
            if (entry->d_name[1] == '\0' || (entry->d_name[1] == '.' && entry->d_name[2] == '\0')) continue;
        }
        *out_entry = (proven_sys_dir_entry_t){0};
        out_entry->name = entry->d_name;
        out_entry->name_len = strlen(entry->d_name);
        out_entry->dev = dir_dev;
        out_entry->ino = (unsigned long long)entry->d_ino;
        out_entry->obj_id_reliable = pd->reliable && out_entry->ino != 0u;

        struct stat st;
        bool known_type = false;
#if defined(DT_UNKNOWN) && defined(DT_LNK) && defined(DT_DIR) && defined(DT_REG)
        unsigned char dt = entry->d_type;
        if (!need_stat) {
            if (dt == DT_DIR) {
                out_entry->is_symlink = false;
                out_entry->is_dir = true;
                out_entry->is_regular = false;
                return 1;
            }
            if (dt != DT_UNKNOWN && dt != DT_LNK && dt != DT_REG) {
                out_entry->is_symlink = false;
                out_entry->is_dir = false;
                out_entry->is_regular = false;
                return 1;
            }
            if (dt == DT_REG && !want_size) {
                out_entry->is_symlink = false;
                out_entry->is_dir = false;
                out_entry->is_regular = true;
                return 1;
            }
        }
        if (dt == DT_REG || dt == DT_DIR || (dt != DT_UNKNOWN && dt != DT_LNK)) {
            out_entry->is_symlink = false;
            known_type = true;
        } else if (dt == DT_LNK) {
            out_entry->is_symlink = true;
            known_type = true;
        }
#endif
        if (!known_type) {
            struct stat lst;
            out_entry->is_symlink = (fstatat(dirfd(d), entry->d_name, &lst, AT_SYMLINK_NOFOLLOW) == 0) &&
                                    S_ISLNK(lst.st_mode);
        }

        int stat_rc = fstatat(dirfd(d), entry->d_name, &st, follow ? 0 : AT_SYMLINK_NOFOLLOW);
        if (stat_rc == 0) {
            out_entry->is_dir = S_ISDIR(st.st_mode);
            out_entry->is_regular = S_ISREG(st.st_mode) != 0;
            if (S_ISREG(st.st_mode)) {
                uint64_t u64 = (st.st_size < 0) ? 0u : (uint64_t)st.st_size;
                out_entry->file_size = u64;
                out_entry->size = (u64 > (uint64_t)PROVEN_SIZE_MAX) ? PROVEN_SIZE_MAX : (size_t)u64;
            } else {
                out_entry->file_size = 0u;
                out_entry->size = 0;
            }
            if (flags & PROVEN_SYS_FS_DIR_OPT_TIMES) {
                out_entry->mtime = (long long)st.st_mtime;
                out_entry->atime = (long long)st.st_atime;
                out_entry->ctime = (long long)st.st_ctime;
#if defined(__APPLE__)
                out_entry->mtime_ns = (unsigned int)st.st_mtimespec.tv_nsec;
                out_entry->atime_ns = (unsigned int)st.st_atimespec.tv_nsec;
                out_entry->ctime_ns = (unsigned int)st.st_ctimespec.tv_nsec;
#else
                out_entry->mtime_ns = (unsigned int)st.st_mtim.tv_nsec;
                out_entry->atime_ns = (unsigned int)st.st_atim.tv_nsec;
                out_entry->ctime_ns = (unsigned int)st.st_ctim.tv_nsec;
#endif
                out_entry->has_times = true;
            }
            if (flags & PROVEN_SYS_FS_DIR_OPT_ATTRS) {
                posix_fill_entry_attrs(&st, S_ISLNK(st.st_mode) != 0, &out_entry->attrs, &out_entry->attrs_supported);
            }
            if (flags & PROVEN_SYS_FS_DIR_OPT_ON_DISK) {
                out_entry->on_disk_bytes = (!out_entry->is_dir && st.st_blocks > 0)
                    ? (uint64_t)st.st_blocks * 512ULL : 0ULL;
                out_entry->has_on_disk = !out_entry->is_dir;
            }
            /* Note: when !follow and entry is a symlink, dev/ino keep directory entry identity or lstat identity */
            out_entry->dev = (unsigned long long)st.st_dev;
            out_entry->ino = (unsigned long long)st.st_ino;
        } else {
            out_entry->is_dir = false;
            out_entry->is_regular = false;
            out_entry->file_size = 0u;
            out_entry->size = 0;
        }
        return 1;
    }
    return (errno != 0) ? -1 : 0;
}

int proven_sys_fs_dir_step(proven_sys_dir_handle_t handle, proven_sys_dir_entry_t *out_entry) {
    return proven_sys_fs_dir_step_ex(handle, PROVEN_SYS_FS_DIR_OPT_FOLLOW | PROVEN_SYS_FS_DIR_OPT_SIZE, out_entry);
}

bool proven_sys_fs_dir_next(proven_sys_dir_handle_t handle, proven_sys_dir_entry_t *out_entry) {
    return proven_sys_fs_dir_step(handle, out_entry) == 1;
}

proven_sys_fs_open_result_t proven_sys_fs_chmod_checked(const char *path, unsigned int perms) {
    if (chmod(path, perms) == 0) return PROVEN_SYS_FS_OPEN_OK;
    return path_refusal(errno);
}

bool proven_sys_fs_chmod(const char *path, unsigned int perms) {
    return proven_sys_fs_chmod_checked(path, perms) == PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_fchmod_checked(proven_sys_file_handle_t handle, unsigned int perms) {
    if (handle.fd < 0) return PROVEN_SYS_FS_OPEN_ERROR;
    return fchmod(handle.fd, (mode_t)perms) == 0 ? PROVEN_SYS_FS_OPEN_OK : path_refusal(errno);
}

bool proven_sys_fs_fchmod(proven_sys_file_handle_t handle, unsigned int perms) {
    return proven_sys_fs_fchmod_checked(handle, perms) == PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_lock_checked(proven_sys_file_handle_t handle, int type, bool wait) {
    if (handle.fd < 0) return PROVEN_SYS_FS_OPEN_ERROR;
    int fd = handle.fd;
    struct flock fl = {0};
    if (type == 0) fl.l_type = F_RDLCK;
    else if (type == 1) fl.l_type = F_WRLCK;
    else fl.l_type = F_UNLCK;
    fl.l_whence = SEEK_SET;
    fl.l_start = 0;
    fl.l_len = 0;
    int cmd = wait ? F_SETLKW : F_SETLK;
    if (fcntl(fd, cmd, &fl) == 0) return PROVEN_SYS_FS_OPEN_OK;
    /* F_SETLK answers EAGAIN or EACCES - POSIX allows either - when another process holds a
     * conflicting lock. F_SETLKW never does: it waits. */
    if (!wait && (errno == EAGAIN || errno == EACCES)) return PROVEN_SYS_FS_OPEN_BUSY;
    return PROVEN_SYS_FS_OPEN_ERROR;
}

bool proven_sys_fs_lock(proven_sys_file_handle_t handle, int type, bool wait) {
    return proven_sys_fs_lock_checked(handle, type, wait) == PROVEN_SYS_FS_OPEN_OK;
}

/* One struct stat into the platform's record: the path form, the _at form and the handle forms
 * all answer through here. False for a regular file too large for size_t. */
static bool posix_fill_stat(const struct stat *st, proven_sys_fs_stat_t *out) {
    if (S_ISREG(st->st_mode)) {
        if (st->st_size < 0 || (uintmax_t)st->st_size > (uintmax_t)PROVEN_SIZE_MAX) return false;
        out->size = (size_t)st->st_size;
    } else {
        out->size = 0;
    }
    out->is_dir = S_ISDIR(st->st_mode);
    out->is_regular = S_ISREG(st->st_mode) != 0;
    out->is_link = S_ISLNK(st->st_mode) != 0;
    out->mode = (unsigned int)st->st_mode;
    out->mtime = (long long)st->st_mtime;
    out->atime = (long long)st->st_atime;
    out->ctime = (long long)st->st_ctime;
#if defined(__APPLE__)
    out->mtime_ns = (unsigned int)st->st_mtimespec.tv_nsec;
    out->atime_ns = (unsigned int)st->st_atimespec.tv_nsec;
    out->ctime_ns = (unsigned int)st->st_ctimespec.tv_nsec;
#else
    out->mtime_ns = (unsigned int)st->st_mtim.tv_nsec;
    out->atime_ns = (unsigned int)st->st_atim.tv_nsec;
    out->ctime_ns = (unsigned int)st->st_ctim.tv_nsec;
#endif
    out->dev = (unsigned long long)st->st_dev;
    out->ino = (unsigned long long)st->st_ino;
    out->uid = (unsigned long long)st->st_uid;
    out->gid = (unsigned long long)st->st_gid;
    out->nlink = (unsigned long long)st->st_nlink;
    out->attrs = 0u;
    posix_fill_entry_attrs(st, out->is_link, &out->attrs, &out->attrs_supported);
    return true;
}

proven_sys_fs_stat_result_t proven_sys_fs_stat_checked(const char *path, proven_sys_fs_stat_t *out_stat) {
    if (!path || !out_stat) return PROVEN_SYS_FS_STAT_ERROR;
    struct stat st;
    if (stat(path, &st) != 0) {
        /* "It is not there" and "I could not find out" are different answers, and a caller
         * about to overwrite a file needs them apart. */
        return (errno == ENOENT || errno == ENOTDIR)
            ? PROVEN_SYS_FS_STAT_NOT_FOUND : PROVEN_SYS_FS_STAT_ERROR;
    }
    return posix_fill_stat(&st, out_stat) ? PROVEN_SYS_FS_STAT_OK : PROVEN_SYS_FS_STAT_ERROR;
}

bool proven_sys_fs_stat(const char *path, proven_sys_fs_stat_t *out_stat) {
    return proven_sys_fs_stat_checked(path, out_stat) == PROVEN_SYS_FS_STAT_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_link_checked(const char *oldpath, const char *newpath) {
    if (link(oldpath, newpath) == 0) return PROVEN_SYS_FS_OPEN_OK;
    return path_refusal(errno);
}

bool proven_sys_fs_link(const char *oldpath, const char *newpath) {
    return proven_sys_fs_link_checked(oldpath, newpath) == PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_symlink_checked(const char *target, const char *linkpath) {
    if (symlink(target, linkpath) == 0) return PROVEN_SYS_FS_OPEN_OK;
    if (errno == ENOENT || errno == ENOTDIR) return PROVEN_SYS_FS_OPEN_NOT_FOUND;
    if (errno == EACCES || errno == EPERM || errno == EROFS) return PROVEN_SYS_FS_OPEN_DENIED;
    return PROVEN_SYS_FS_OPEN_ERROR;
}

bool proven_sys_fs_symlink(const char *target, const char *linkpath) {
    return proven_sys_fs_symlink_checked(target, linkpath) == PROVEN_SYS_FS_OPEN_OK;
}

#include <sys/mman.h>

proven_sys_mmap_res_t proven_sys_fs_create(proven_sys_file_handle_t handle, size_t offset, size_t size, int prot, int flags) {
    proven_sys_mmap_res_t res = { .ptr = NULL, .internal_handle = NULL };
    if (handle.fd < 0) return res;
    int fd = handle.fd;
    int p = 0;
    if (prot & 0x01) p |= PROT_READ;
    if (prot & 0x02) p |= PROT_WRITE;
    if (prot & 0x04) p |= PROT_EXEC;

    int f = 0;
    if (flags & 0x01) f |= MAP_PRIVATE;
    if (flags & 0x02) f |= MAP_SHARED;

    off_t mmap_offset = (off_t)offset;
    if ((size_t)mmap_offset != offset) return res;

    void *ptr = mmap(NULL, size, p, f, fd, mmap_offset);
    if (ptr == MAP_FAILED) return res;

    res.ptr = ptr;
    return res;
}

size_t proven_sys_fs_mmap_offset_granularity(void) {
    long page_size = sysconf(_SC_PAGESIZE);
    if (page_size <= 0) {
        page_size = 4096;
    }
    return (size_t)page_size;
}

bool proven_sys_fs_destroy(void *ptr, size_t size, void *internal_handle) {
    (void)internal_handle;
    return munmap(ptr, size) == 0;
}

bool proven_sys_fs_sync(void *ptr, size_t size) {
    return msync(ptr, size, MS_SYNC) == 0;
}

/* ===========================================================================================
 * A directory handle and calls under it (RFC-0070 P1). POSIX: the *at calls with O_NOFOLLOW; a
 * refusal is then classified by looking at the name without following it, because the errno a
 * system gives for "a link was there" differs (ELOOP, EMLINK, ENOTDIR with O_DIRECTORY).
 * =========================================================================================== */

#define DIRH_NONE ((proven_sys_dirh_t){ .fd = -1 })

/* What `name` of `dfd` is, not following it: 'l' a link, 'd' a directory, 'o' anything else, 0 nothing
 * (or it could not be told). */
static char posix_kind_at(int dfd, const char *name) {
    struct stat st;
    if (fstatat(dfd, name, &st, AT_SYMLINK_NOFOLLOW) != 0) return 0;
    return S_ISLNK(st.st_mode) ? 'l' : S_ISDIR(st.st_mode) ? 'd' : 'o';
}

bool proven_sys_fs_dirh_valid(proven_sys_dirh_t dir) { return dir.fd > 0; }

/* Never fd 0 for a directory handle: fs.c reads a zeroed handle as "none". A program that closed stdin
 * gets 0 from the next open, so that one is moved up. */
static proven_sys_dirh_t posix_dirh(int fd) {
    if (fd == 0) {
        int moved = fcntl(fd, F_DUPFD_CLOEXEC, 1);
        (void)close(fd);
        fd = moved;
    }
    return (proven_sys_dirh_t){ .fd = fd };
}

proven_sys_dirh_t proven_sys_fs_dirh_open(const char *path, proven_sys_fs_open_result_t *reason) {
    int fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd >= 0) {
        proven_sys_dirh_t h = posix_dirh(fd);
        *reason = h.fd > 0 ? PROVEN_SYS_FS_OPEN_OK : PROVEN_SYS_FS_OPEN_ERROR;
        return h;
    }
    *reason = dir_refusal(path, errno);
    return DIRH_NONE;
}

proven_sys_dirh_t proven_sys_fs_dirh_open_at_ex(proven_sys_dirh_t dir, const char *name, bool follow_symlinks,
                                                bool allow_non_link_reparse, proven_sys_fs_open_result_t *reason) {
    (void)allow_non_link_reparse;
    int oflags = O_RDONLY | O_DIRECTORY | O_CLOEXEC | (follow_symlinks ? 0 : O_NOFOLLOW);
    int fd = openat(dir.fd, name, oflags);
    if (fd >= 0) {
        proven_sys_dirh_t h = posix_dirh(fd);
        *reason = h.fd > 0 ? PROVEN_SYS_FS_OPEN_OK : PROVEN_SYS_FS_OPEN_ERROR;
        return h;
    }
    int e = errno;
    char k = posix_kind_at(dir.fd, name);
    *reason = (!follow_symlinks && k == 'l') ? PROVEN_SYS_FS_OPEN_IS_LINK
            : (e == ENOTDIR || k == 'o') ? PROVEN_SYS_FS_OPEN_NOT_DIR : open_reason(e);
    return DIRH_NONE;
}

proven_sys_dirh_t proven_sys_fs_dirh_open_at(proven_sys_dirh_t dir, const char *name, proven_sys_fs_open_result_t *reason) {
    return proven_sys_fs_dirh_open_at_ex(dir, name, false, false, reason);
}

void proven_sys_fs_dirh_close(proven_sys_dirh_t dir) {
    if (dir.fd >= 0) (void)close(dir.fd);
}

proven_sys_file_handle_t proven_sys_fs_open_at_ex(proven_sys_dirh_t dir, const char *name, int flags,
                                                   bool follow_symlinks, bool allow_non_link_reparse,
                                                   proven_sys_fs_open_result_t *reason) {
    (void)allow_non_link_reparse;
    const bool wants_read = (flags & PROVEN_SYS_FS_READ) != 0;
    const bool wants_write = (flags & (PROVEN_SYS_FS_WRITE | PROVEN_SYS_FS_APPEND)) != 0;
    int o = (wants_read && wants_write) ? O_RDWR : wants_write ? O_WRONLY : O_RDONLY;
    if (flags & PROVEN_SYS_FS_APPEND) o |= O_APPEND;
    if (flags & PROVEN_SYS_FS_CREATE_NEW) o |= O_CREAT | O_EXCL;
    else if (flags & PROVEN_SYS_FS_CREATE) o |= O_CREAT;
    if (flags & PROVEN_SYS_FS_TRUNC) o |= O_TRUNC;
    if (flags & PROVEN_SYS_FS_PROBE) o |= O_NONBLOCK;
    if (!follow_symlinks) o |= O_NOFOLLOW;
    int fd = openat(dir.fd, name, o | O_CLOEXEC, (flags & (PROVEN_SYS_FS_PRIVATE | PROVEN_SYS_FS_OWNER_ONLY)) ? 0600 : 0666);
    if (fd < 0) {
        int e = errno;
        char k = posix_kind_at(dir.fd, name);
        *reason = (!follow_symlinks && k == 'l') ? PROVEN_SYS_FS_OPEN_IS_LINK
                : (e == EISDIR || k == 'd') ? PROVEN_SYS_FS_OPEN_IS_DIR : open_reason(e);
        return (proven_sys_file_handle_t){ .fd = -1 };
    }
    struct stat st;
    const bool known = fstat(fd, &st) == 0;
    if (!known || S_ISDIR(st.st_mode)) {
        int e = errno;
        (void)close(fd);
        *reason = known ? PROVEN_SYS_FS_OPEN_IS_DIR : open_reason(e);
        return (proven_sys_file_handle_t){ .fd = -1 };
    }
    if (flags & PROVEN_SYS_FS_PROBE) posix_blocking(fd);
    *reason = PROVEN_SYS_FS_OPEN_OK;
    return (proven_sys_file_handle_t){ .fd = fd };
}

proven_sys_file_handle_t proven_sys_fs_open_at(proven_sys_dirh_t dir, const char *name, int flags,
                                               proven_sys_fs_open_result_t *reason) {
    return proven_sys_fs_open_at_ex(dir, name, flags, false, false, reason);
}

proven_sys_fs_open_result_t proven_sys_fs_mkdir_at(proven_sys_dirh_t dir, const char *name, bool owner_only) {
    if (mkdirat(dir.fd, name, owner_only ? 0700 : 0777) == 0) return PROVEN_SYS_FS_OPEN_OK;
    int e = errno;
    if (e == EEXIST && posix_kind_at(dir.fd, name) == 'l') return PROVEN_SYS_FS_OPEN_IS_LINK;
    return path_refusal(e);
}

proven_sys_fs_open_result_t proven_sys_fs_remove_at(proven_sys_dirh_t dir, const char *name, bool is_dir) {
    if (unlinkat(dir.fd, name, is_dir ? AT_REMOVEDIR : 0) == 0) return PROVEN_SYS_FS_OPEN_OK;
    int e = errno;
    char k = posix_kind_at(dir.fd, name);
    if (!is_dir && k == 'd') return PROVEN_SYS_FS_OPEN_IS_DIR;          /* EISDIR, or EPERM on some */
    if (is_dir && (k == 'l' || k == 'o')) return PROVEN_SYS_FS_OPEN_NOT_DIR;
    if (e == EEXIST || e == ENOTEMPTY) return PROVEN_SYS_FS_OPEN_NOT_EMPTY;  /* POSIX allows either */
    return path_refusal(e);
}

/* A rename that refuses a taken name, where no system call does it whole: a second hard link, which the
 * system refuses in one step when `to_name` is taken, and then the first name goes. Between the two
 * both names are the same file. A directory has no hard links, and some file systems have none at all:
 * UNSUPPORTED. If the first name cannot go, the second is taken away again and nothing has changed. */
static proven_sys_fs_open_result_t posix_link_rename(proven_sys_dirh_t from, const char *from_name,
                                                     proven_sys_dirh_t to, const char *to_name) {
    if (posix_kind_at(from.fd, from_name) == 'd') return PROVEN_SYS_FS_OPEN_UNSUPPORTED;
    if (linkat(from.fd, from_name, to.fd, to_name, 0) != 0) {
        int e = errno;
        if (e == EEXIST) return PROVEN_SYS_FS_OPEN_EXISTS;
        /* EPERM: no hard links here, or not of this file. EMLINK: no more of it. Not a refusal of the rename. */
        if (e == EPERM || e == EMLINK || e == EOPNOTSUPP || e == ENOSYS || e == EINVAL) return PROVEN_SYS_FS_OPEN_UNSUPPORTED;
        return path_refusal(e);
    }
    if (unlinkat(from.fd, from_name, 0) == 0) return PROVEN_SYS_FS_OPEN_OK;
    int e = errno;
    if (e == ENOENT) return PROVEN_SYS_FS_OPEN_OK;   /* another process took the first name away: the file is at `to_name` */
    struct stat a, b;
    if (fstatat(from.fd, from_name, &a, AT_SYMLINK_NOFOLLOW) == 0 && fstatat(to.fd, to_name, &b, AT_SYMLINK_NOFOLLOW) == 0 &&
        a.st_dev == b.st_dev && a.st_ino == b.st_ino)
        (void)unlinkat(to.fd, to_name, 0);
    return path_refusal(e);
}

proven_sys_fs_open_result_t proven_sys_fs_rename_at(proven_sys_dirh_t from, const char *from_name,
                                                    proven_sys_dirh_t to, const char *to_name, bool replace) {
    int r;
    if (replace) {
        r = renameat(from.fd, from_name, to.fd, to_name);
    } else {
#if defined(__linux__) && defined(SYS_renameat2)
        r = (int)syscall(SYS_renameat2, from.fd, from_name, to.fd, to_name, 1u /* RENAME_NOREPLACE */);
        if (r != 0 && (errno == EINVAL || errno == ENOSYS)) return posix_link_rename(from, from_name, to, to_name);
#elif defined(__APPLE__) && defined(RENAME_EXCL)
        r = renameatx_np(from.fd, from_name, to.fd, to_name, RENAME_EXCL);
        if (r != 0 && (errno == ENOTSUP || errno == EINVAL)) return posix_link_rename(from, from_name, to, to_name);
#else
        /* No system call that refuses a taken name in the same step. Checking first and renaming
         * after would be the race this API exists to close; a hard link is not. */
        return posix_link_rename(from, from_name, to, to_name);
#endif
    }
    if (r == 0) return PROVEN_SYS_FS_OPEN_OK;
    int e = errno;
    if (e == EEXIST) return replace ? PROVEN_SYS_FS_OPEN_NOT_EMPTY : PROVEN_SYS_FS_OPEN_EXISTS;
    if (e == ENOTEMPTY) return PROVEN_SYS_FS_OPEN_NOT_EMPTY;
    if (e == EISDIR) return PROVEN_SYS_FS_OPEN_IS_DIR;
    if (e == ENOTDIR && posix_kind_at(from.fd, from_name) != 0) return PROVEN_SYS_FS_OPEN_NOT_DIR;
    return path_refusal(e);
}

proven_sys_fs_stat_result_t proven_sys_fs_stat_at(proven_sys_dirh_t dir, const char *name, proven_sys_fs_stat_t *out) {
    struct stat st;
    if (fstatat(dir.fd, name, &st, AT_SYMLINK_NOFOLLOW) != 0)
        return (errno == ENOENT || errno == ENOTDIR) ? PROVEN_SYS_FS_STAT_NOT_FOUND : PROVEN_SYS_FS_STAT_ERROR;
    return posix_fill_stat(&st, out) ? PROVEN_SYS_FS_STAT_OK : PROVEN_SYS_FS_STAT_ERROR;
}

bool proven_sys_fs_fstat(proven_sys_file_handle_t file, proven_sys_fs_stat_t *out) {
    struct stat st;
    return file.fd >= 0 && fstat(file.fd, &st) == 0 && posix_fill_stat(&st, out);
}

bool proven_sys_fs_dirh_stat(proven_sys_dirh_t dir, proven_sys_fs_stat_t *out) {
    struct stat st;
    return dir.fd >= 0 && fstat(dir.fd, &st) == 0 && posix_fill_stat(&st, out);
}

static void posix_times(struct timespec ts[2], long long as, unsigned int ans, long long ms, unsigned int mns) {
    ts[0].tv_sec = (time_t)as;
    ts[0].tv_nsec = ans == PROVEN_SYS_FS_TIME_KEEP ? UTIME_OMIT : (long)ans;
    ts[1].tv_sec = (time_t)ms;
    ts[1].tv_nsec = mns == PROVEN_SYS_FS_TIME_KEEP ? UTIME_OMIT : (long)mns;
}

proven_sys_fs_open_result_t proven_sys_fs_set_times(proven_sys_file_handle_t file, long long atime, unsigned int atime_ns,
                                                    long long mtime, unsigned int mtime_ns) {
    struct timespec ts[2];
    posix_times(ts, atime, atime_ns, mtime, mtime_ns);
    return futimens(file.fd, ts) == 0 ? PROVEN_SYS_FS_OPEN_OK : path_refusal(errno);
}

proven_sys_fs_open_result_t proven_sys_fs_set_times_at(proven_sys_dirh_t dir, const char *name, long long atime,
                                                       unsigned int atime_ns, long long mtime, unsigned int mtime_ns) {
    struct timespec ts[2];
    posix_times(ts, atime, atime_ns, mtime, mtime_ns);
    return utimensat(dir.fd, name, ts, AT_SYMLINK_NOFOLLOW) == 0 ? PROVEN_SYS_FS_OPEN_OK : path_refusal(errno);
}

proven_sys_dir_handle_t proven_sys_fs_dir_open_dirh(proven_sys_dirh_t dir) {
    /* Not dup(): a duplicate shares the directory's read position, so a second listing would start
     * where the first stopped. "." opened again is a description of its own. */
    int fd = openat(dir.fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return (proven_sys_dir_handle_t){ .internal = NULL };
    DIR *d = fdopendir(fd);
    if (!d) { (void)close(fd); return (proven_sys_dir_handle_t){ .internal = NULL }; }
    return posix_dir_wrap(d);
}

static size_t posix_final_name_fd(int fd, char *out, size_t cap, bool *unsupported) {
    *unsupported = false;
    if (fd < 0) return 0;
#if defined(__linux__)
    char link[64];
    (void)snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
    /* readlink does not say how long the name is when it does not fit: give it room and ask again. */
    char buf[4096];
    ssize_t n = readlink(link, buf, sizeof buf);
    if (n < 0 && errno == ENOENT) *unsupported = true;   /* the descriptor is open: there is no /proc here */
    if (n <= 0) return 0;
    if ((size_t)n >= sizeof buf) {
        for (size_t room = sizeof buf * 2; room <= ((size_t)1 << 20); room *= 2) {
            char *big = malloc(room);
            if (!big) return 0;
            n = readlink(link, big, room);
            if (n > 0 && (size_t)n < room) {
                if ((size_t)n <= cap) memcpy(out, big, (size_t)n);
                free(big);
                return (size_t)n;
            }
            free(big);
            if (n <= 0) return 0;
        }
        return 0;
    }
    if ((size_t)n <= cap) memcpy(out, buf, (size_t)n);
    return (size_t)n;
#elif defined(__APPLE__) && defined(F_GETPATH)
    char buf[PATH_MAX];
    if (fcntl(fd, F_GETPATH, buf) == -1) return 0;
    size_t n = strlen(buf);
    if (n <= cap) memcpy(out, buf, n);
    return n;
#else
    (void)out; (void)cap;
    *unsupported = true;
    return 0;
#endif
}

size_t proven_sys_fs_final_name(proven_sys_file_handle_t file, char *out, size_t cap, bool *unsupported) {
    return posix_final_name_fd(file.fd, out, cap, unsupported);
}

size_t proven_sys_fs_dirh_final_name(proven_sys_dirh_t dir, char *out, size_t cap, bool *unsupported) {
    return posix_final_name_fd(dir.fd, out, cap, unsupported);
}

proven_sys_dirh_t proven_sys_fs_dirh_dup(proven_sys_dirh_t dir, proven_sys_fs_open_result_t *reason) {
    if (dir.fd < 0) { if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR; return DIRH_NONE; }
    int fd = openat(dir.fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) { if (reason) *reason = open_reason(errno); return DIRH_NONE; }
    proven_sys_dirh_t h = posix_dirh(fd);
    if (reason) *reason = h.fd > 0 ? PROVEN_SYS_FS_OPEN_OK : PROVEN_SYS_FS_OPEN_ERROR;
    return h;
}

proven_sys_fs_open_result_t proven_sys_fs_is_owner_only_dirh(proven_sys_dirh_t dir, bool *out) {
    if (!out) return PROVEN_SYS_FS_OPEN_ERROR;
    *out = false;
    if (dir.fd < 0) return PROVEN_SYS_FS_OPEN_ERROR;
    struct stat st;
    if (fstat(dir.fd, &st) != 0) return open_reason(errno);
    *out = st.st_uid == geteuid() && (st.st_mode & 077) == 0;
    return PROVEN_SYS_FS_OPEN_OK;
}

static void posix_fill_obj_id(int fd, const struct stat *st, const char *path, proven_sys_fs_obj_id_t *out) {
    out->volume_id = (uint64_t)st->st_dev;
    out->file_id_lo = (uint64_t)st->st_ino;
    out->file_id_hi = 0u;
    out->nlink = (uint64_t)st->st_nlink;
    out->reliable = true;
#if defined(__linux__)
    struct statfs sfs;
    if ((fd >= 0 ? fstatfs(fd, &sfs) : statfs(path, &sfs)) == 0) {
        unsigned long long ft = (unsigned long long)sfs.f_type;
        if (ft == 0x4D44ULL || ft == 0x2011BAB0ULL) out->reliable = false;
    }
#else
    (void)fd; (void)path;
#endif
}

proven_sys_fs_open_result_t proven_sys_fs_obj_id_file(proven_sys_file_handle_t file, proven_sys_fs_obj_id_t *out) {
    if (!out || file.fd < 0) return PROVEN_SYS_FS_OPEN_ERROR;
    struct stat st;
    if (fstat(file.fd, &st) != 0) return open_reason(errno);
    posix_fill_obj_id(file.fd, &st, NULL, out);
    return PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_obj_id_dirh(proven_sys_dirh_t dir, proven_sys_fs_obj_id_t *out) {
    if (!out || dir.fd < 0) return PROVEN_SYS_FS_OPEN_ERROR;
    struct stat st;
    if (fstat(dir.fd, &st) != 0) return open_reason(errno);
    posix_fill_obj_id(dir.fd, &st, NULL, out);
    return PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_obj_id_path(const char *path, proven_sys_fs_obj_id_t *out) {
    if (!out || !path) return PROVEN_SYS_FS_OPEN_ERROR;
    struct stat st;
    if (stat(path, &st) != 0) return open_reason(errno);
    posix_fill_obj_id(-1, &st, path, out);
    return PROVEN_SYS_FS_OPEN_OK;
}

static size_t posix_readlink_impl(bool is_at, int dfd, const char *name, char *out, size_t cap,
                                  proven_sys_fs_open_result_t *reason) {
    char buf[4096];
    ssize_t n = is_at ? readlinkat(dfd, name, buf, sizeof buf) : readlink(name, buf, sizeof buf);
    if (n < 0) {
        int e = errno;
        if (reason) *reason = (e == EINVAL) ? PROVEN_SYS_FS_OPEN_NOT_LINK : open_reason(e);
        return 0;
    }
    if ((size_t)n < sizeof buf) {
        size_t res = (size_t)n;
        if (res <= cap && res > 0) memcpy(out, buf, res);
        if (reason) *reason = PROVEN_SYS_FS_OPEN_OK;
        return res;
    }
    for (size_t room = sizeof buf * 2; room <= ((size_t)1 << 20); room *= 2) {
        char *big = malloc(room);
        if (!big) {
            if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR;
            return 0;
        }
        n = is_at ? readlinkat(dfd, name, big, room) : readlink(name, big, room);
        if (n < 0) {
            int e = errno;
            free(big);
            if (reason) *reason = (e == EINVAL) ? PROVEN_SYS_FS_OPEN_NOT_LINK : open_reason(e);
            return 0;
        }
        if ((size_t)n < room) {
            size_t res = (size_t)n;
            if (res <= cap && res > 0) memcpy(out, big, res);
            free(big);
            if (reason) *reason = PROVEN_SYS_FS_OPEN_OK;
            return res;
        }
        free(big);
    }
    if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR;
    return 0;
}

proven_sys_fs_open_result_t proven_sys_fs_copy_link_at(proven_sys_dirh_t from, const char *name, const char *target,
                                                       proven_sys_dirh_t to, const char *new_name, const char *new_path) {
    (void)from; (void)name; (void)new_path;
    if (symlinkat(target, to.fd, new_name) == 0) return PROVEN_SYS_FS_OPEN_OK;
    switch (errno) {
        case ENOENT: case ENOTDIR:            return PROVEN_SYS_FS_OPEN_NOT_FOUND;
        case EACCES: case EPERM: case EROFS:  return PROVEN_SYS_FS_OPEN_DENIED;   /* EPERM: a file system without links */
        case EEXIST:                          return PROVEN_SYS_FS_OPEN_EXISTS;
        case ENOSPC:                          return PROVEN_SYS_FS_OPEN_NO_SPACE;
        case ENOSYS: case EOPNOTSUPP:         return PROVEN_SYS_FS_OPEN_UNSUPPORTED;
        default:                              return PROVEN_SYS_FS_OPEN_ERROR;
    }
}

size_t proven_sys_fs_readlink_at(proven_sys_dirh_t dir, const char *name, char *out, size_t cap,
                                 proven_sys_fs_open_result_t *reason) {
    if (dir.fd < 0 || !name) { if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR; return 0; }
    return posix_readlink_impl(true, dir.fd, name, out, cap, reason);
}

size_t proven_sys_fs_readlink(const char *path, char *out, size_t cap,
                              proven_sys_fs_open_result_t *reason) {
    if (!path) { if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR; return 0; }
    return posix_readlink_impl(false, -1, path, out, cap, reason);
}

static unsigned int posix_mutable_attrs(void) {
    unsigned int m = PROVEN_SYS_FS_ATTR_READONLY;
#if (defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)) && defined(UF_HIDDEN)
    m |= PROVEN_SYS_FS_ATTR_HIDDEN;
#endif
    return m;
}

static proven_sys_fs_open_result_t posix_apply_attrs_fd(int fd, const struct stat *st, unsigned int mask, unsigned int values) {
    if (mask & PROVEN_SYS_FS_ATTR_READONLY) {
        mode_t m = st->st_mode & 07777u;
        if (values & PROVEN_SYS_FS_ATTR_READONLY) m &= (mode_t)~0222u;
        else m |= (mode_t)0200u;
        if (fchmod(fd, m) != 0) return path_refusal(errno);
    }
#if (defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)) && defined(UF_HIDDEN)
    if (mask & PROVEN_SYS_FS_ATTR_HIDDEN) {
        unsigned long flags = (unsigned long)st->st_flags;
        if (values & PROVEN_SYS_FS_ATTR_HIDDEN) flags |= (unsigned long)UF_HIDDEN;
        else flags &= ~(unsigned long)UF_HIDDEN;
        if (fchflags(fd, (unsigned int)flags) != 0) return path_refusal(errno);
    }
#else
    (void)values;
#endif
    return PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_chmod_at(proven_sys_dirh_t dir, const char *name, unsigned int perms) {
    if (dir.fd < 0 || !name) return PROVEN_SYS_FS_OPEN_ERROR;
    int fd = openat(dir.fd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd >= 0) {
        struct stat st;
        if (fstat(fd, &st) == 0 && S_ISLNK(st.st_mode)) {
            (void)close(fd);
            return PROVEN_SYS_FS_OPEN_IS_LINK;
        }
        int r = fchmod(fd, (mode_t)perms);
        int e = errno;
        (void)close(fd);
        return r == 0 ? PROVEN_SYS_FS_OPEN_OK : path_refusal(e);
    }
    int e = errno;
    if (e == ELOOP) return PROVEN_SYS_FS_OPEN_IS_LINK;
    if (e == EACCES || e == EPERM) {
        if (posix_kind_at(dir.fd, name) == 'l') return PROVEN_SYS_FS_OPEN_IS_LINK;
        return fchmodat(dir.fd, name, (mode_t)perms, 0) == 0 ? PROVEN_SYS_FS_OPEN_OK : path_refusal(errno);
    }
    return open_reason(e);
}

proven_sys_fs_open_result_t proven_sys_fs_set_attrs(proven_sys_file_handle_t handle,
                                                    unsigned int mask, unsigned int values) {
    if (handle.fd < 0 || (mask & ~PROVEN_SYS_FS_ATTR_ALL) != 0u) return PROVEN_SYS_FS_OPEN_ERROR;
    if ((mask & ~posix_mutable_attrs()) != 0u) return PROVEN_SYS_FS_OPEN_UNSUPPORTED;
    if (mask == 0u) return PROVEN_SYS_FS_OPEN_OK;
    struct stat st;
    if (fstat(handle.fd, &st) != 0) return path_refusal(errno);
    return posix_apply_attrs_fd(handle.fd, &st, mask, values);
}

proven_sys_fs_open_result_t proven_sys_fs_set_attrs_at(proven_sys_dirh_t dir, const char *name,
                                                       unsigned int mask, unsigned int values) {
    if (dir.fd < 0 || !name || (mask & ~PROVEN_SYS_FS_ATTR_ALL) != 0u) return PROVEN_SYS_FS_OPEN_ERROR;
    if ((mask & ~posix_mutable_attrs()) != 0u) return PROVEN_SYS_FS_OPEN_UNSUPPORTED;
    struct stat st;
    if (fstatat(dir.fd, name, &st, AT_SYMLINK_NOFOLLOW) != 0) return open_reason(errno);
    if (S_ISLNK(st.st_mode)) return PROVEN_SYS_FS_OPEN_IS_LINK;
    if (mask == 0u) return PROVEN_SYS_FS_OPEN_OK;

    int fd = openat(dir.fd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd >= 0) {
        struct stat fst;
        proven_sys_fs_open_result_t r = (fstat(fd, &fst) == 0)
            ? (S_ISLNK(fst.st_mode) ? PROVEN_SYS_FS_OPEN_IS_LINK : posix_apply_attrs_fd(fd, &fst, mask, values))
            : path_refusal(errno);
        (void)close(fd);
        return r;
    }
    int e = errno;
    if (e == ELOOP) return PROVEN_SYS_FS_OPEN_IS_LINK;
    if ((e == EACCES || e == EPERM) && (mask & PROVEN_SYS_FS_ATTR_READONLY) == mask) {
        mode_t m = st.st_mode & 07777u;
        if (values & PROVEN_SYS_FS_ATTR_READONLY) m &= (mode_t)~0222u;
        else m |= (mode_t)0200u;
        return fchmodat(dir.fd, name, m, 0) == 0 ? PROVEN_SYS_FS_OPEN_OK : path_refusal(errno);
    }
    return open_reason(e);
}

static uint64_t posix_sat_mul(uint64_t a, uint64_t b) {
    if (a == 0u || b == 0u) return 0u;
    if (a > UINT64_MAX / b) return UINT64_MAX;
    return a * b;
}

static void posix_fill_statfs(const struct statvfs *vfs, int fd, const char *path, proven_sys_fs_statfs_t *out) {
    uint64_t bsize = vfs->f_frsize ? (uint64_t)vfs->f_frsize : (uint64_t)vfs->f_bsize;
    out->block_size = bsize;
    out->total_bytes = posix_sat_mul(bsize, (uint64_t)vfs->f_blocks);
    out->free_bytes = posix_sat_mul(bsize, (uint64_t)vfs->f_bfree);
    out->avail_bytes = posix_sat_mul(bsize, (uint64_t)vfs->f_bavail);
    out->max_name_bytes = (vfs->f_namemax > (unsigned long)UINT32_MAX) ? UINT32_MAX : (uint32_t)vfs->f_namemax;
    uint32_t flags = PROVEN_SYS_FS_STATFS_SUPPORTS_FILE_IDS | PROVEN_SYS_FS_STATFS_SUPPORTS_SYMLINKS |
                     PROVEN_SYS_FS_STATFS_SUPPORTS_PERMS;
    if (vfs->f_flag & ST_RDONLY) flags |= PROVEN_SYS_FS_STATFS_READ_ONLY;
#if defined(__linux__)
    struct statfs sfs;
    if ((fd >= 0 ? fstatfs(fd, &sfs) : statfs(path, &sfs)) == 0) {
        unsigned long long ft = (unsigned long long)sfs.f_type;
        if (ft == 0x6969ULL || ft == 0xFF534D42ULL || ft == 0xFE534D42ULL ||
            ft == 0x517BULL || ft == 0x01021997ULL || ft == 0x5346414FULL) {
            flags |= PROVEN_SYS_FS_STATFS_REMOTE;
        }
        if (ft == 0x4D44ULL) {
            flags &= ~(PROVEN_SYS_FS_STATFS_SUPPORTS_SYMLINKS | PROVEN_SYS_FS_STATFS_SUPPORTS_PERMS);
        } else {
            flags |= PROVEN_SYS_FS_STATFS_CASE_SENSITIVE;
        }
    } else {
        flags |= PROVEN_SYS_FS_STATFS_CASE_SENSITIVE;
    }
#elif defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
    struct statfs sfs;
    if ((fd >= 0 ? fstatfs(fd, &sfs) : statfs(path, &sfs)) == 0) {
        if (!(sfs.f_flags & MNT_LOCAL)) flags |= PROVEN_SYS_FS_STATFS_REMOTE;
    }
#if defined(_PC_CASE_SENSITIVE)
    long cs = (fd >= 0) ? fpathconf(fd, _PC_CASE_SENSITIVE) : pathconf(path, _PC_CASE_SENSITIVE);
    if (cs > 0) flags |= PROVEN_SYS_FS_STATFS_CASE_SENSITIVE;
#endif
#else
    (void)fd; (void)path;
    flags |= PROVEN_SYS_FS_STATFS_CASE_SENSITIVE;
#endif
    out->flags = flags;
}

proven_sys_fs_open_result_t proven_sys_fs_statfs_dirh(proven_sys_dirh_t dir, proven_sys_fs_statfs_t *out) {
    if (dir.fd < 0 || !out) return PROVEN_SYS_FS_OPEN_ERROR;
    struct statvfs vfs;
    if (fstatvfs(dir.fd, &vfs) != 0) return open_reason(errno);
    posix_fill_statfs(&vfs, dir.fd, NULL, out);
    return PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_statfs_file(proven_sys_file_handle_t handle, proven_sys_fs_statfs_t *out) {
    if (handle.fd < 0 || !out) return PROVEN_SYS_FS_OPEN_ERROR;
    struct statvfs vfs;
    if (fstatvfs(handle.fd, &vfs) != 0) return open_reason(errno);
    posix_fill_statfs(&vfs, handle.fd, NULL, out);
    return PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_statfs(const char *path, proven_sys_fs_statfs_t *out) {
    if (!path || !out) return PROVEN_SYS_FS_OPEN_ERROR;
    struct statvfs vfs;
    if (statvfs(path, &vfs) != 0) return open_reason(errno);
    posix_fill_statfs(&vfs, -1, path, out);
    return PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_make_owner_only_at(proven_sys_dirh_t dir, const char *name) {
    if (dir.fd < 0 || !name) return PROVEN_SYS_FS_OPEN_ERROR;
    int fd = openat(dir.fd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd >= 0) {
        struct stat st;
        if (fstat(fd, &st) != 0) { int e = errno; (void)close(fd); return open_reason(e); }
        if (S_ISLNK(st.st_mode)) { (void)close(fd); return PROVEN_SYS_FS_OPEN_IS_LINK; }
        int r = fchmod(fd, st.st_mode & 0700u);
        int e = errno;
        (void)close(fd);
        return r == 0 ? PROVEN_SYS_FS_OPEN_OK : path_refusal(e);
    }
    int e = errno;
    if (e == ELOOP) return PROVEN_SYS_FS_OPEN_IS_LINK;
    if (e == EACCES || e == EPERM) {
        struct stat st;
        if (fstatat(dir.fd, name, &st, AT_SYMLINK_NOFOLLOW) != 0) return open_reason(errno);
        if (S_ISLNK(st.st_mode)) return PROVEN_SYS_FS_OPEN_IS_LINK;
        return fchmodat(dir.fd, name, st.st_mode & 0700u, 0) == 0 ? PROVEN_SYS_FS_OPEN_OK : path_refusal(errno);
    }
    return open_reason(e);
}

proven_sys_fs_open_result_t proven_sys_fs_is_owner_only_at(proven_sys_dirh_t dir, const char *name, bool *out) {
    if (!out) return PROVEN_SYS_FS_OPEN_ERROR;
    *out = false;
    if (dir.fd < 0 || !name) return PROVEN_SYS_FS_OPEN_ERROR;
    struct stat st;
    if (fstatat(dir.fd, name, &st, AT_SYMLINK_NOFOLLOW) != 0) return open_reason(errno);
    if (S_ISLNK(st.st_mode)) return PROVEN_SYS_FS_OPEN_IS_LINK;
    *out = st.st_uid == geteuid() && (st.st_mode & 077) == 0;
    return PROVEN_SYS_FS_OPEN_OK;
}

static size_t posix_copy_out(const char *src, size_t len, char *out, size_t cap,
                             proven_sys_fs_open_result_t *reason) {
    if (reason) *reason = PROVEN_SYS_FS_OPEN_OK;
    if (len <= cap && out && len > 0) memcpy(out, src, len);
    return len;
}

#if defined(__linux__)
static bool posix_fstype_is_remote(const char *ft) {
    return strcmp(ft, "nfs") == 0 || strcmp(ft, "nfs4") == 0 ||
           strcmp(ft, "cifs") == 0 || strncmp(ft, "smb", 3) == 0 ||
           strcmp(ft, "9p") == 0 || strcmp(ft, "ncpfs") == 0 ||
           strcmp(ft, "afs") == 0 || strcmp(ft, "ceph") == 0 ||
           strcmp(ft, "glusterfs") == 0 || strcmp(ft, "lustre") == 0 ||
           strcmp(ft, "davfs") == 0 ||
           strcmp(ft, "fuse.sshfs") == 0 || strcmp(ft, "fuse.rclone") == 0 ||
           strcmp(ft, "fuse.s3fs") == 0 || strcmp(ft, "fuse.gvfsd-fuse") == 0;
}

static bool posix_fstype_is_virtual(const char *ft) {
    static const char *const virt[] = {
        "proc", "sysfs", "devtmpfs", "devpts", "tmpfs", "ramfs", "cgroup", "cgroup2",
        "pstore", "bpf", "tracefs", "debugfs", "securityfs", "configfs", "fusectl",
        "hugetlbfs", "mqueue", "autofs", "nsfs", "binfmt_misc", "efivarfs",
        "selinuxfs", "rpc_pipefs", "overlay", "squashfs", "rootfs"
    };
    for (size_t i = 0; i < sizeof virt / sizeof virt[0]; ++i) {
        if (strcmp(ft, virt[i]) == 0) return true;
    }
    return false;
}

static size_t posix_unescape_mount(const char *src, char *dst, size_t cap) {
    size_t j = 0;
    for (size_t i = 0; src[i] != '\0' && j + 1 < cap; ++i) {
        if (src[i] == '\\' && src[i + 1] >= '0' && src[i + 1] <= '3' &&
            src[i + 2] >= '0' && src[i + 2] <= '7' &&
            src[i + 3] >= '0' && src[i + 3] <= '7') {
            int val = ((src[i + 1] - '0') << 6) | ((src[i + 2] - '0') << 3) | (src[i + 3] - '0');
            dst[j++] = (char)val;
            i += 3;
        } else {
            dst[j++] = src[i];
        }
    }
    dst[j] = '\0';
    return j;
}

static bool posix_path_prefix_match(const char *path, size_t plen, const char *mnt, size_t mlen) {
    if (mlen == 1 && mnt[0] == '/') return plen >= 1 && path[0] == '/';
    if (plen < mlen) return false;
    if (memcmp(path, mnt, mlen) != 0) return false;
    return plen == mlen || path[mlen] == '/';
}
#endif

proven_sys_fs_open_result_t proven_sys_fs_roots(proven_sys_fs_root_cb_t cb, void *ctx) {
    if (!cb) return PROVEN_SYS_FS_OPEN_ERROR;
    proven_sys_fs_root_entry_t root_e = {
        .path = "/", .path_len = 1u, .label = "/", .label_len = 1u,
        .kind = PROVEN_SYS_FS_ROOT_FIXED, .writable = true
    };
    if (!cb(ctx, &root_e)) return PROVEN_SYS_FS_OPEN_OK;
#if defined(__linux__)
    FILE *fp = fopen("/proc/self/mounts", "r");
    if (fp) {
        char line[4096];
        char seen[128][512];
        size_t seen_cnt = 0;
        bool cut = false;                             /* inside a line that did not fit: left out */
        while (fgets(line, (int)sizeof line, fp)) {
            const bool skip = cut;
            cut = strchr(line, '\n') == NULL;
            if (skip || cut) continue;
            char *sp1 = strchr(line, ' ');
            if (!sp1) continue;
            char *mnt_raw = sp1 + 1;
            char *sp2 = strchr(mnt_raw, ' ');
            if (!sp2) continue;
            *sp2 = '\0';
            char *ft = sp2 + 1;
            char *sp3 = strchr(ft, ' ');
            if (!sp3) continue;
            *sp3 = '\0';
            char *opts = sp3 + 1;
            char *sp4 = strchr(opts, ' ');
            if (sp4) *sp4 = '\0';

            char mnt[1024];
            size_t mlen = posix_unescape_mount(mnt_raw, mnt, sizeof mnt);
            if (mlen <= 1 || strcmp(mnt, "/") == 0 || mlen + 1 >= sizeof mnt) continue;   /* the last: cut short */
            if (posix_fstype_is_virtual(ft)) continue;

            bool dup = false;
            if (mlen < sizeof seen[0]) {
                for (size_t i = 0; i < seen_cnt; ++i) {
                    if (strcmp(seen[i], mnt) == 0) { dup = true; break; }
                }
            }
            if (dup) continue;
            if (seen_cnt < 128 && mlen < sizeof seen[0]) {
                memcpy(seen[seen_cnt++], mnt, mlen + 1);
            }

            proven_sys_fs_root_kind_t k = PROVEN_SYS_FS_ROOT_POSIX_MOUNT;
            if (posix_fstype_is_remote(ft)) k = PROVEN_SYS_FS_ROOT_REMOTE;
            else if (strcmp(ft, "iso9660") == 0 || strcmp(ft, "udf") == 0) k = PROVEN_SYS_FS_ROOT_OPTICAL;

            bool ro = (strncmp(opts, "ro", 2) == 0 && (opts[2] == ',' || opts[2] == '\0')) ||
                      (strstr(opts, ",ro,") != NULL) ||
                      (strlen(opts) >= 3 && strcmp(opts + strlen(opts) - 3, ",ro") == 0);
            const char *slash = strrchr(mnt, '/');
            const char *lbl = (slash && slash[1] != '\0') ? slash + 1 : mnt;
            proven_sys_fs_root_entry_t e = {
                .path = mnt, .path_len = mlen,
                .label = lbl, .label_len = strlen(lbl),
                .kind = k, .writable = !ro
            };
            if (!cb(ctx, &e)) break;
        }
        fclose(fp);
    }
#elif defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
    struct statfs *mnts = NULL;
    int count = getmntinfo(&mnts, MNT_NOWAIT);
    for (int i = 0; i < count; ++i) {
        if (strcmp(mnts[i].f_mntonname, "/") == 0) continue;
        proven_sys_fs_root_kind_t k = (mnts[i].f_flags & MNT_LOCAL) ? PROVEN_SYS_FS_ROOT_POSIX_MOUNT : PROVEN_SYS_FS_ROOT_REMOTE;
        const char *slash = strrchr(mnts[i].f_mntonname, '/');
        const char *lbl = (slash && slash[1] != '\0') ? slash + 1 : mnts[i].f_mntonname;
        proven_sys_fs_root_entry_t e = {
            .path = mnts[i].f_mntonname, .path_len = strlen(mnts[i].f_mntonname),
            .label = lbl, .label_len = strlen(lbl),
            .kind = k, .writable = (mnts[i].f_flags & MNT_RDONLY) == 0
        };
        if (!cb(ctx, &e)) break;
    }
#endif
    return PROVEN_SYS_FS_OPEN_OK;
}

static bool posix_resolve_home(char *buf, size_t cap) {
    const char *h = getenv("HOME");
    if (h && h[0] == '/') {
        size_t n = strlen(h);
        while (n > 1 && h[n - 1] == '/') --n;
        if (n < cap) { memcpy(buf, h, n); buf[n] = '\0'; return true; }
    }
    struct passwd ent, *pw = NULL;
    char text[4096];                                  /* the texts of one account; a longer entry is "none" */
    if (getpwuid_r(geteuid(), &ent, text, sizeof text, &pw) != 0) pw = NULL;
    if (pw && pw->pw_dir && pw->pw_dir[0] == '/') {
        size_t n = strlen(pw->pw_dir);
        while (n > 1 && pw->pw_dir[n - 1] == '/') --n;
        if (n < cap) { memcpy(buf, pw->pw_dir, n); buf[n] = '\0'; return true; }
    }
    return false;
}

static bool posix_parse_user_dir(const char *config_dir, const char *home, const char *key,
                                 char *out, size_t cap) {
    char ud_path[2048];
    if (snprintf(ud_path, sizeof ud_path, "%s/user-dirs.dirs", config_dir) >= (int)sizeof ud_path) return false;
    FILE *fp = fopen(ud_path, "r");
    if (!fp) return false;
    size_t klen = strlen(key);
    char line[2048];
    bool found = false;
    while (fgets(line, (int)sizeof line, fp)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') ++p;
        if (*p == '#' || *p == '\n' || *p == '\0') continue;
        if (strncmp(p, key, klen) != 0 || p[klen] != '=') continue;
        p += klen + 1;
        if (*p == '"') ++p;
        size_t len = strlen(p);
        while (len > 0 && (p[len - 1] == '\n' || p[len - 1] == '\r' || p[len - 1] == ' ' || p[len - 1] == '"')) {
            p[--len] = '\0';
        }
        if (strncmp(p, "$HOME/", 6) == 0 && home && home[0]) {
            if (snprintf(out, cap, "%s/%s", home, p + 6) < (int)cap) found = true;
        } else if (strcmp(p, "$HOME") == 0 && home && home[0]) {
            if (snprintf(out, cap, "%s", home) < (int)cap) found = true;
        } else if (p[0] == '/') {
            if (len < cap) { memcpy(out, p, len + 1); found = true; }
        }
        if (found) break;
    }
    fclose(fp);
    return found;
}

size_t proven_sys_fs_known_dir(proven_sys_fs_known_dir_t kind, char *out, size_t cap,
                               proven_sys_fs_open_result_t *reason) {
    if (kind == PROVEN_SYS_FS_KNOWN_TEMP) {
        size_t tlen = 0;
        if (proven_sys_fs_temp_dir(out ? out : (char[1]){0}, out ? cap : 0, &tlen)) {
            if (reason) *reason = PROVEN_SYS_FS_OPEN_OK;
            return tlen;
        }
        const char *td = getenv("TMPDIR");
        if (!td || td[0] != '/') td = "/tmp";
        return posix_copy_out(td, strlen(td), out, cap, reason);
    }

    char home[2048];
    if (!posix_resolve_home(home, sizeof home)) {
        if (reason) *reason = PROVEN_SYS_FS_OPEN_NOT_FOUND;
        return 0;
    }
    if (kind == PROVEN_SYS_FS_KNOWN_HOME) return posix_copy_out(home, strlen(home), out, cap, reason);

    char cfg[2560];
    const char *xcfg = getenv("XDG_CONFIG_HOME");
    if (xcfg && xcfg[0] == '/') {
        size_t n = strlen(xcfg);
        while (n > 1 && xcfg[n - 1] == '/') --n;
        if (n < sizeof cfg) { memcpy(cfg, xcfg, n); cfg[n] = '\0'; }
        else snprintf(cfg, sizeof cfg, "%s/.config", home);
    } else {
        snprintf(cfg, sizeof cfg, "%s/.config", home);
    }
    if (kind == PROVEN_SYS_FS_KNOWN_CONFIG) return posix_copy_out(cfg, strlen(cfg), out, cap, reason);

    if (kind == PROVEN_SYS_FS_KNOWN_DATA) {
        const char *xd = getenv("XDG_DATA_HOME");
        if (xd && xd[0] == '/') return posix_copy_out(xd, strlen(xd), out, cap, reason);
        char buf[2560];
        int n = snprintf(buf, sizeof buf, "%s/.local/share", home);
        if (n <= 0 || (size_t)n >= sizeof buf) { if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR; return 0; }
        return posix_copy_out(buf, (size_t)n, out, cap, reason);
    }
    if (kind == PROVEN_SYS_FS_KNOWN_CACHE) {
        const char *xc = getenv("XDG_CACHE_HOME");
        if (xc && xc[0] == '/') return posix_copy_out(xc, strlen(xc), out, cap, reason);
        char buf[2560];
        int n = snprintf(buf, sizeof buf, "%s/.cache", home);
        if (n <= 0 || (size_t)n >= sizeof buf) { if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR; return 0; }
        return posix_copy_out(buf, (size_t)n, out, cap, reason);
    }

    const char *env_key = NULL;
    const char *fallback_sub = NULL;
    switch (kind) {
        case PROVEN_SYS_FS_KNOWN_DESKTOP:   env_key = "XDG_DESKTOP_DIR";   fallback_sub = "Desktop";   break;
        case PROVEN_SYS_FS_KNOWN_DOCUMENTS: env_key = "XDG_DOCUMENTS_DIR"; fallback_sub = "Documents"; break;
        case PROVEN_SYS_FS_KNOWN_DOWNLOADS: env_key = "XDG_DOWNLOAD_DIR";  fallback_sub = "Downloads"; break;
        case PROVEN_SYS_FS_KNOWN_PICTURES:  env_key = "XDG_PICTURES_DIR";  fallback_sub = "Pictures";  break;
        case PROVEN_SYS_FS_KNOWN_VIDEOS:    env_key = "XDG_VIDEOS_DIR";    fallback_sub = "Videos";    break;
        case PROVEN_SYS_FS_KNOWN_MUSIC:     env_key = "XDG_MUSIC_DIR";     fallback_sub = "Music";     break;
        default:
            if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR;
            return 0;
    }
    const char *ev = getenv(env_key);
    if (ev && ev[0] == '/') return posix_copy_out(ev, strlen(ev), out, cap, reason);
    char buf[2560];
    if (posix_parse_user_dir(cfg, home, env_key, buf, sizeof buf)) {
        return posix_copy_out(buf, strlen(buf), out, cap, reason);
    }
    int n = snprintf(buf, sizeof buf, "%s/%s", home, fallback_sub);
    if (n <= 0 || (size_t)n >= sizeof buf) { if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR; return 0; }
    return posix_copy_out(buf, (size_t)n, out, cap, reason);
}

size_t proven_sys_fs_absolute(const char *path, char *out, size_t cap,
                              proven_sys_fs_open_result_t *reason) {
    if (!path || !path[0]) {
        if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR;
        return 0;
    }
    if (path[0] == '/') return posix_copy_out(path, strlen(path), out, cap, reason);
    char cwd[4096];
    if (!getcwd(cwd, sizeof cwd)) {
        if (reason) *reason = open_reason(errno);
        return 0;
    }
    size_t clen = strlen(cwd);
    size_t plen = strlen(path);
    bool cwd_root = (clen == 1 && cwd[0] == '/');
    size_t need = clen + (cwd_root ? 0u : 1u) + plen;
    if (reason) *reason = PROVEN_SYS_FS_OPEN_OK;
    if (need <= cap && out) {
        memcpy(out, cwd, clen);
        size_t pos = clen;
        if (!cwd_root) out[pos++] = '/';
        memcpy(out + pos, path, plen);
    }
    return need;
}

proven_sys_fs_open_result_t proven_sys_fs_is_remote(const char *path, bool *out_remote) {
    if (!out_remote) return PROVEN_SYS_FS_OPEN_ERROR;
    *out_remote = false;
    if (!path || !path[0]) return PROVEN_SYS_FS_OPEN_ERROR;

    char abs_buf[4096];
    const char *p = path;
    size_t plen = strlen(path);
    if (path[0] != '/') {
        proven_sys_fs_open_result_t ar = PROVEN_SYS_FS_OPEN_OK;
        size_t an = proven_sys_fs_absolute(path, abs_buf, sizeof abs_buf - 1, &ar);
        if (ar != PROVEN_SYS_FS_OPEN_OK || an == 0 || an >= sizeof abs_buf) {
            return ar != PROVEN_SYS_FS_OPEN_OK ? ar : PROVEN_SYS_FS_OPEN_ERROR;
        }
        abs_buf[an] = '\0';
        p = abs_buf;
        plen = an;
    }

#if defined(__linux__)
    FILE *fp = fopen("/proc/self/mounts", "r");
    if (fp) {
        char line[4096];
        size_t best_len = 0;
        bool best_remote = false;
        bool cut = false;                             /* inside a line that did not fit: left out */
        while (fgets(line, (int)sizeof line, fp)) {
            const bool skip = cut;
            cut = strchr(line, '\n') == NULL;
            if (skip || cut) continue;
            char *sp1 = strchr(line, ' ');
            if (!sp1) continue;
            char *mnt_raw = sp1 + 1;
            char *sp2 = strchr(mnt_raw, ' ');
            if (!sp2) continue;
            *sp2 = '\0';
            char *ft = sp2 + 1;
            char *sp3 = strchr(ft, ' ');
            if (sp3) *sp3 = '\0';

            char mnt[1024];
            size_t mlen = posix_unescape_mount(mnt_raw, mnt, sizeof mnt);
            if (mlen > best_len && posix_path_prefix_match(p, plen, mnt, mlen)) {
                best_len = mlen;
                best_remote = posix_fstype_is_remote(ft);
            }
        }
        fclose(fp);
        if (best_len > 0) {
            *out_remote = best_remote;
            return PROVEN_SYS_FS_OPEN_OK;
        }
    }
    /* Fallback if /proc/self/mounts unavailable: check longest existing ancestor with statfs */
    char probe[4096];
    if (plen >= sizeof probe) return PROVEN_SYS_FS_OPEN_ERROR;
    memcpy(probe, p, plen + 1);
    for (;;) {
        struct statfs sfs;
        if (statfs(probe, &sfs) == 0) {
            unsigned long long ft = (unsigned long long)sfs.f_type;
            *out_remote = (ft == 0x6969ULL || ft == 0xFF534D42ULL || ft == 0xFE534D42ULL ||
                           ft == 0x517BULL || ft == 0x01021997ULL || ft == 0x5346414FULL);
            return PROVEN_SYS_FS_OPEN_OK;
        }
        char *sl = strrchr(probe, '/');
        if (!sl) break;
        if (sl == probe) { probe[1] = '\0'; break; }
        *sl = '\0';
    }
    return PROVEN_SYS_FS_OPEN_OK;
#elif defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
    char probe[4096];
    if (plen >= sizeof probe) return PROVEN_SYS_FS_OPEN_ERROR;
    memcpy(probe, p, plen + 1);
    for (;;) {
        struct statfs sfs;
        if (statfs(probe, &sfs) == 0) {
            *out_remote = !(sfs.f_flags & MNT_LOCAL);
            return PROVEN_SYS_FS_OPEN_OK;
        }
        char *sl = strrchr(probe, '/');
        if (!sl) break;
        if (sl == probe) { probe[1] = '\0'; break; }
        *sl = '\0';
    }
    return PROVEN_SYS_FS_OPEN_OK;
#else
    (void)p; (void)plen;
    *out_remote = false;
    return PROVEN_SYS_FS_OPEN_OK;
#endif
}

proven_sys_fs_open_result_t proven_sys_fs_on_disk_size(const char *path, uint64_t *out_bytes) {
    if (!out_bytes) return PROVEN_SYS_FS_OPEN_ERROR;
    *out_bytes = 0;
    if (!path) return PROVEN_SYS_FS_OPEN_ERROR;
    struct stat st;
    if (lstat(path, &st) != 0) return open_reason(errno);
    if (S_ISDIR(st.st_mode)) { *out_bytes = 0; return PROVEN_SYS_FS_OPEN_OK; }
    *out_bytes = (st.st_blocks > 0) ? (uint64_t)st.st_blocks * 512ULL : 0ULL;
    return PROVEN_SYS_FS_OPEN_OK;
}

/* ---- File operations (RFC-0078 phase 4, proven/fs_ops.h) ---- */

proven_sys_fs_open_result_t proven_sys_fs_copy_native(proven_sys_file_handle_t in, proven_sys_dirh_t dir,
                                                      const char *name, proven_sys_fs_copy_progress_fn progress,
                                                      void *ctx, bool *cancelled) {
    (void)in; (void)dir; (void)name; (void)progress; (void)ctx;
    if (cancelled) *cancelled = false;
    return PROVEN_SYS_FS_OPEN_UNSUPPORTED;   /* the copy loop: copy_file_range, then read and write */
}

proven_sys_fs_open_result_t proven_sys_fs_copy_range(proven_sys_file_handle_t in, proven_sys_file_handle_t out,
                                                     size_t max, size_t *copied) {
    if (copied) *copied = 0;
#if defined(__linux__) && defined(SYS_copy_file_range)
    for (;;) {
        long r = syscall(SYS_copy_file_range, in.fd, (void *)0, out.fd, (void *)0, max, 0u);
        if (r >= 0) {
            if (copied) *copied = (size_t)r;
            return PROVEN_SYS_FS_OPEN_OK;
        }
        int e = errno;
        if (e == EINTR) continue;
        if (posix_no_space(e)) return PROVEN_SYS_FS_OPEN_NO_SPACE;
        if (e == ENOSYS || e == EXDEV || e == EINVAL || e == EOPNOTSUPP || e == EBADF || e == EPERM ||
            e == ETXTBSY || e == EOVERFLOW) return PROVEN_SYS_FS_OPEN_UNSUPPORTED;
        return PROVEN_SYS_FS_OPEN_ERROR;
    }
#else
    (void)in; (void)out; (void)max;
    return PROVEN_SYS_FS_OPEN_UNSUPPORTED;
#endif
}

proven_sys_fs_open_result_t proven_sys_fs_replace_keeping(const char *target, const char *replacement,
                                                          const char *backup) {
    (void)target; (void)replacement; (void)backup;
    return PROVEN_SYS_FS_OPEN_UNSUPPORTED;
}

proven_sys_fs_open_result_t proven_sys_fs_trash_supported(const char *path, bool *out) {
    (void)path;
    if (out) *out = false;
    return PROVEN_SYS_FS_OPEN_UNSUPPORTED;
}

proven_sys_fs_open_result_t proven_sys_fs_trash_path(const char *path, bool allow_rename, char *left_at, size_t left_cap) {
    (void)path;
    (void)allow_rename;
    if (left_at && left_cap) left_at[0] = 0;
    return PROVEN_SYS_FS_OPEN_UNSUPPORTED;
}

void proven_sys_fs_trash_paths(const char *const *paths, size_t n, proven_sys_fs_open_result_t *res, bool *literal) {
    (void)paths;
    for (size_t i = 0; res && literal && i < n; ++i) { res[i] = PROVEN_SYS_FS_OPEN_UNSUPPORTED; literal[i] = false; }
}

bool proven_sys_fs_local_time_text(char out[20]) {
    time_t now = time(NULL);
    struct tm lt;
    if (now == (time_t)-1 || !localtime_r(&now, &lt)) return false;
    return strftime(out, 20, "%Y-%m-%dT%H:%M:%S", &lt) == 19;
}

bool proven_sys_fs_user_id(unsigned long long *out) {
    if (!out) return false;
    *out = (unsigned long long)geteuid();
    return true;
}

bool proven_sys_fs_dirh_writable(proven_sys_dirh_t dir) {
    return dir.fd >= 0 && faccessat(dir.fd, ".", W_OK | X_OK, AT_EACCESS) == 0;
}

proven_sys_fs_open_result_t proven_sys_fs_link_at(proven_sys_dirh_t from, const char *from_name,
                                                  proven_sys_dirh_t to, const char *to_name) {
    if (!from_name || !to_name) return PROVEN_SYS_FS_OPEN_ERROR;
    if (linkat(from.fd, from_name, to.fd, to_name, 0) == 0) return PROVEN_SYS_FS_OPEN_OK;
    int e = errno;
    if (e == EOPNOTSUPP || e == ENOSYS) return PROVEN_SYS_FS_OPEN_UNSUPPORTED;
    return path_refusal(e);
}

#else
/* A translation unit must not be empty. */
typedef int proven_sys_fs_posix_unused_t;
#endif
