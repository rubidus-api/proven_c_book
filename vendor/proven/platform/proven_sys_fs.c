/* SPDX-License-Identifier: MIT */
#if !defined(_WIN32) && !defined(_WIN64)
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE                    /* O_TMPFILE */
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
#endif

#include "proven_sys_fs.h"
#include <sys/stat.h>

#if defined(_WIN32) || defined(_WIN64)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <direct.h>
#include <io.h>
#else
#include <unistd.h>
#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <time.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>
#endif

// Internal helper for UTF-8 to Wide conversion on Windows
#if defined(_WIN32) || defined(_WIN64)
/*
 * UTF-8 to UTF-16 and nothing else: no GetFullPathNameW. For text that is not a path to open
 * now - a symlink's TARGET, which the link resolves later from its own directory. Passing it
 * through utf8_to_wide_alloc made every relative target absolute against the CURRENT directory,
 * so "sub/rel -> t" pointed at ./t instead of sub/t (B-033, measured on Windows 11).
 */
static wchar_t *utf8_to_wide_plain(const char *src) {
    if (!src) return NULL;
    int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, -1, NULL, 0);
    if (len <= 0) return NULL;
    wchar_t *dst = HeapAlloc(GetProcessHeap(), 0, (size_t)len * sizeof(wchar_t));
    if (!dst) return NULL;
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, -1, dst, len) <= 0) {
        HeapFree(GetProcessHeap(), 0, dst);
        return NULL;
    }
    return dst;
}

static wchar_t *utf8_to_wide_alloc(const char *src) {
    if (!src) return NULL;
    int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, -1, NULL, 0);
    if (len <= 0) return NULL;
    
    // Allocate temporary buffer for initial conversion
    size_t len_sz = (size_t)len;
    wchar_t *tmp = HeapAlloc(GetProcessHeap(), 0, len_sz * sizeof(wchar_t));
    if (!tmp) return NULL;
    
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, -1, tmp, len) <= 0) {
        HeapFree(GetProcessHeap(), 0, tmp);
        return NULL;
    }

    // Get full path length
    DWORD full_len = GetFullPathNameW(tmp, 0, NULL, NULL);
    if (full_len == 0) {
        HeapFree(GetProcessHeap(), 0, tmp);
        return NULL;
    }

    // Allocate enough including potential \\?\ prefix
    wchar_t *dst = HeapAlloc(GetProcessHeap(), 0, (full_len + 8) * sizeof(wchar_t));
    if (!dst) {
        HeapFree(GetProcessHeap(), 0, tmp);
        return NULL;
    }

    GetFullPathNameW(tmp, full_len, dst, NULL);
    HeapFree(GetProcessHeap(), 0, tmp);

    // If it's a long absolute path and not already prefixed
    if (full_len >= MAX_PATH && wcsncmp(dst, L"\\\\?\\", 4) != 0 && wcsncmp(dst, L"\\\\.\\", 4) != 0) {
        wchar_t *prefixed = HeapAlloc(GetProcessHeap(), 0, (full_len + 8) * sizeof(wchar_t));
        if (prefixed) {
            if (wcsncmp(dst, L"\\\\", 2) == 0) { // UNC path
                lstrcpyW(prefixed, L"\\\\?\\UNC\\");
                lstrcatW(prefixed, dst + 2);
            } else {
                lstrcpyW(prefixed, L"\\\\?\\");
                lstrcatW(prefixed, dst);
            }
            HeapFree(GetProcessHeap(), 0, dst);
            return prefixed;
        }
    }

    return dst;
}
#endif

/* Why an open failed, from the system's number. */
#if defined(_WIN32) || defined(_WIN64)
static proven_sys_fs_open_result_t open_reason(DWORD e) {
    if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return PROVEN_SYS_FS_OPEN_NOT_FOUND;
    if (e == ERROR_ACCESS_DENIED) return PROVEN_SYS_FS_OPEN_DENIED;
    if (e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION) return PROVEN_SYS_FS_OPEN_BUSY;
    if (e == ERROR_FILE_EXISTS || e == ERROR_ALREADY_EXISTS) return PROVEN_SYS_FS_OPEN_EXISTS;
    return PROVEN_SYS_FS_OPEN_ERROR;
}
#else
static proven_sys_fs_open_result_t open_reason(int e) {
    if (e == ENOENT || e == ENOTDIR) return PROVEN_SYS_FS_OPEN_NOT_FOUND;
    if (e == EACCES || e == EPERM || e == EROFS) return PROVEN_SYS_FS_OPEN_DENIED;
    if (e == EBUSY || e == ETXTBSY) return PROVEN_SYS_FS_OPEN_BUSY;
    if (e == EEXIST) return PROVEN_SYS_FS_OPEN_EXISTS;
    return PROVEN_SYS_FS_OPEN_ERROR;
}
#endif

proven_sys_file_handle_t proven_sys_fs_open_checked(const char *path, int flags,
                                                    proven_sys_fs_open_result_t *out_reason) {
    proven_sys_fs_open_result_t reason = PROVEN_SYS_FS_OPEN_OK;
    if (!path) {
        if (out_reason) *out_reason = PROVEN_SYS_FS_OPEN_ERROR;
#if defined(_WIN32) || defined(_WIN64)
        return (proven_sys_file_handle_t){ .handle = NULL };
#else
        return (proven_sys_file_handle_t){ .fd = -1 };
#endif
    }
#if defined(_WIN32) || defined(_WIN64)
    wchar_t *wpath = utf8_to_wide_alloc(path);
    if (!wpath) return (proven_sys_file_handle_t){ .handle = NULL };

    DWORD access = 0;
    if (flags & PROVEN_SYS_FS_READ) access |= GENERIC_READ;
    if (flags & PROVEN_SYS_FS_APPEND) {
        access |= FILE_APPEND_DATA;
    } else if (flags & PROVEN_SYS_FS_WRITE) {
        access |= GENERIC_WRITE;
    }
    if ((flags & PROVEN_SYS_FS_TRUNC) && !(flags & PROVEN_SYS_FS_APPEND)) access |= GENERIC_WRITE;

    DWORD disposition = OPEN_EXISTING;
    if (flags & PROVEN_SYS_FS_CREATE_NEW) {
        disposition = CREATE_NEW;
    } else if ((flags & PROVEN_SYS_FS_CREATE) && (flags & PROVEN_SYS_FS_TRUNC)) {
        disposition = CREATE_ALWAYS;
    } else if (flags & PROVEN_SYS_FS_CREATE) {
        disposition = OPEN_ALWAYS;
    } else if (flags & PROVEN_SYS_FS_TRUNC) {
        disposition = TRUNCATE_EXISTING;
    }

    DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

    HANDLE h = CreateFileW(wpath, access, share, NULL, disposition, FILE_ATTRIBUTE_NORMAL, NULL);
    /* Read the error BEFORE the free: HeapFree can overwrite the thread's last-error value. */
    DWORD open_error = (h == INVALID_HANDLE_VALUE) ? GetLastError() : 0;
    HeapFree(GetProcessHeap(), 0, wpath);
    if (h == INVALID_HANDLE_VALUE) {
        reason = open_reason(open_error);
        if (out_reason) *out_reason = reason;
        SetLastError(open_error);
        return (proven_sys_file_handle_t){ .handle = NULL };
    }

    if (out_reason) *out_reason = PROVEN_SYS_FS_OPEN_OK;
    return (proven_sys_file_handle_t){ .handle = (void*)h };
#else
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
    
    /* The mode argument only matters when this call CREATES the file. PRIVATE means the
     * file is owner-only from its first instant - not created wide and narrowed after,
     * which leaves a window a descriptor can be opened in and never closes again. */
    const int create_mode = (flags & PROVEN_SYS_FS_PRIVATE) ? 0600 : 0666;
    int fd = open(path, o_flags, create_mode);
    if (fd < 0) {
        reason = open_reason(errno);
        if (out_reason) *out_reason = reason;
        return (proven_sys_file_handle_t){ .fd = -1 };
    }
    if (out_reason) *out_reason = PROVEN_SYS_FS_OPEN_OK;
    return (proven_sys_file_handle_t){ .fd = fd };
#endif
}

proven_sys_file_handle_t proven_sys_fs_open_nameless(const char *dir, proven_sys_fs_open_result_t *reason, bool *unknown) {
    *unknown = true;
    *reason = PROVEN_SYS_FS_OPEN_ERROR;
#if defined(_WIN32) || defined(_WIN64)
    (void)dir;
    return (proven_sys_file_handle_t){ .handle = NULL };
#else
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
#endif
}

proven_sys_file_handle_t proven_sys_fs_open_vanishing(const char *path, proven_sys_fs_open_result_t *reason) {
    *reason = PROVEN_SYS_FS_OPEN_ERROR;
#if defined(_WIN32) || defined(_WIN64)
    wchar_t *wpath = utf8_to_wide_alloc(path);
    if (!wpath) return (proven_sys_file_handle_t){ .handle = NULL };
    const HANDLE h = CreateFileW(wpath, GENERIC_READ | GENERIC_WRITE | DELETE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    const DWORD open_error = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    HeapFree(GetProcessHeap(), 0, wpath);
    *reason = h == INVALID_HANDLE_VALUE ? open_reason(open_error) : PROVEN_SYS_FS_OPEN_OK;
    return (proven_sys_file_handle_t){ .handle = h == INVALID_HANDLE_VALUE ? NULL : (void *)h };
#else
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
#endif
}

proven_sys_file_handle_t proven_sys_fs_open(const char *path, int flags) {
    return proven_sys_fs_open_checked(path, flags, NULL);
}

bool proven_sys_fs_close(proven_sys_file_handle_t handle) {
#if defined(_WIN32) || defined(_WIN64)
    if (!handle.handle) return false;
    return CloseHandle((HANDLE)handle.handle) != 0;
#else
    if (handle.fd < 0) return false;
    /* EINTR on close: on Linux the descriptor is closed anyway, and retrying could close
     * a descriptor another thread has just been given. Treat it as closed. */
    if (close(handle.fd) != 0) {
        return errno == EINTR;
    }
    return true;
#endif
}

proven_sys_result_size_t proven_sys_fs_read(proven_sys_file_handle_t handle, void *buf, size_t size) {
#if defined(_WIN32) || defined(_WIN64)
    if (!handle.handle) return (proven_sys_result_size_t){ PROVEN_ERR_INVALID_ARG, 0 };
#else
    if (handle.fd < 0) return (proven_sys_result_size_t){ PROVEN_ERR_INVALID_ARG, 0 };
#endif
    if (size > 0 && !buf) return (proven_sys_result_size_t){ PROVEN_ERR_INVALID_ARG, 0 };
    if (size == 0) return (proven_sys_result_size_t){ PROVEN_OK, 0 };

#if defined(_WIN32) || defined(_WIN64)
    HANDLE h = (HANDLE)handle.handle;
    DWORD to_read = (size > 0x7FFFFFFF) ? 0x7FFFFFFF : (DWORD)size;
    DWORD read_bytes = 0;
    if (ReadFile(h, buf, to_read, &read_bytes, NULL)) {
        if (read_bytes == 0) return (proven_sys_result_size_t){ PROVEN_ERR_EOF, 0 };
        return (proven_sys_result_size_t){ PROVEN_OK, (size_t)read_bytes };
    } else {
        DWORD err = GetLastError();
        /* A pipe whose writer has closed says BROKEN_PIPE where read(2) returns 0: that is
         * the end of the stream, not a fault. */
        if (err == ERROR_HANDLE_EOF || err == ERROR_BROKEN_PIPE) return (proven_sys_result_size_t){ PROVEN_ERR_EOF, 0 };
        return (proven_sys_result_size_t){ PROVEN_ERR_IO, 0 };
    }
#else
    int fd = handle.fd;
    size_t to_read = (size > 0x7FFFFFFF) ? 0x7FFFFFFF : size;
    ssize_t r;
    do {
        r = read(fd, buf, to_read);
    } while (r < 0 && errno == EINTR);
    
    if (r < 0) return (proven_sys_result_size_t){ PROVEN_ERR_IO, 0 };
    if (r == 0) return (proven_sys_result_size_t){ PROVEN_ERR_EOF, 0 };
    return (proven_sys_result_size_t){ PROVEN_OK, (size_t)r };
#endif
}

proven_sys_result_size_t proven_sys_fs_write(proven_sys_file_handle_t handle, const void *buf, size_t size) {
#if defined(_WIN32) || defined(_WIN64)
    if (!handle.handle) return (proven_sys_result_size_t){ PROVEN_ERR_INVALID_ARG, 0 };
#else
    if (handle.fd < 0) return (proven_sys_result_size_t){ PROVEN_ERR_INVALID_ARG, 0 };
#endif
    if (size > 0 && !buf) return (proven_sys_result_size_t){ PROVEN_ERR_INVALID_ARG, 0 };
    if (size == 0) return (proven_sys_result_size_t){ PROVEN_OK, 0 };

#if defined(_WIN32) || defined(_WIN64)
    HANDLE h = (HANDLE)handle.handle;
    DWORD to_write = (size > 0x7FFFFFFF) ? 0x7FFFFFFF : (DWORD)size;
    DWORD written = 0;
    if (WriteFile(h, buf, to_write, &written, NULL)) {
        if (written == 0) return (proven_sys_result_size_t){ PROVEN_ERR_IO, 0 };
        return (proven_sys_result_size_t){ PROVEN_OK, (size_t)written };
    } else {
        return (proven_sys_result_size_t){ PROVEN_ERR_IO, 0 };
    }
#else
    int fd = handle.fd;
    size_t to_write = (size > 0x7FFFFFFF) ? 0x7FFFFFFF : size;
    ssize_t r;
    do {
        r = write(fd, buf, to_write);
    } while (r < 0 && errno == EINTR);
    
    if (r < 0) return (proven_sys_result_size_t){ PROVEN_ERR_IO, 0 };
    if (r == 0) return (proven_sys_result_size_t){ PROVEN_ERR_IO, 0 };
    return (proven_sys_result_size_t){ PROVEN_OK, (size_t)r };
#endif
}

proven_sys_result_size_t proven_sys_fs_size(proven_sys_file_handle_t handle) {
#if defined(_WIN32) || defined(_WIN64)
    if (!handle.handle) return (proven_sys_result_size_t){ PROVEN_ERR_INVALID_ARG, 0 };
    if (GetFileType((HANDLE)handle.handle) != FILE_TYPE_DISK) {
        return (proven_sys_result_size_t){ PROVEN_OK, 0 };
    }
    LARGE_INTEGER li;
    if (GetFileSizeEx((HANDLE)handle.handle, &li)) {
        uint64_t sz = (uint64_t)li.QuadPart;
        if (sz > (uint64_t)PROVEN_SIZE_MAX) return (proven_sys_result_size_t){ PROVEN_ERR_OVERFLOW, 0 };
        return (proven_sys_result_size_t){ PROVEN_OK, (size_t)sz };
    }
    return (proven_sys_result_size_t){ PROVEN_ERR_IO, 0 };
#else
    if (handle.fd < 0) return (proven_sys_result_size_t){ PROVEN_ERR_INVALID_ARG, 0 };
    struct stat st;
    if (fstat(handle.fd, &st) == 0) {
        if (!S_ISREG(st.st_mode)) return (proven_sys_result_size_t){ PROVEN_OK, 0 };
        if (st.st_size < 0) return (proven_sys_result_size_t){ PROVEN_ERR_IO, 0 };
        if ((uintmax_t)st.st_size > (uintmax_t)PROVEN_SIZE_MAX) return (proven_sys_result_size_t){ PROVEN_ERR_OVERFLOW, 0 };
        return (proven_sys_result_size_t){ PROVEN_OK, (size_t)st.st_size };
    }
    return (proven_sys_result_size_t){ PROVEN_ERR_IO, 0 };
#endif
}

#if defined(_WIN32) || defined(_WIN64)
/*
 * MoveFileExW answers ERROR_ACCESS_DENIED to every refusal of a replacement - measured on
 * Windows 11 (2026-09-11): a read-only destination, AND a destination another process holds
 * open with any sharing mode, FILE_SHARE_DELETE included. It never reported a sharing
 * violation. So its error cannot tell "protected" from "busy", and mapping it straight to
 * DENIED told a caller to give up on a file that was merely in use.
 *
 * This asks the destination itself, after the fact. It is a HEURISTIC - the state can
 * change between the failed rename and this probe - but each answer is what the file
 * says now:
 *   - READONLY attribute set                   -> DENIED (the user protected it)
 *   - opening it for DELETE hits a sharing
 *     violation                                -> BUSY   (someone holds it without DELETE sharing)
 *   - that open is itself ACCESS_DENIED        -> DENIED (an ACL, not a holder)
 *   - that open succeeds                       -> BUSY   (deletable yet not replaceable: a holder
 *                                                          that allowed DELETE sharing - measured)
 *   - anything else (gone, path trouble)       -> DENIED (the original answer, unrefined)
 * ACL-denied cases were not reproduced on the test machine: a deny-DELETE entry on the file
 * alone did not stop the replacement there (the directory's delete-child right won).
 */
/*
 * FILE_RENAME_INFO with the Flags member (the header calls the class FileRenameInfoEx).
 * Declared here because older mingw headers carry neither the class nor the flags.
 */
typedef struct {
    DWORD flags;
    HANDLE root_directory;
    DWORD file_name_length;
    WCHAR file_name[1];
} proven_rename_info_ex_t;
#define PROVEN_FILE_RENAME_INFO_EX_CLASS     22
#define PROVEN_FILE_RENAME_REPLACE_IF_EXISTS 0x1u
#define PROVEN_FILE_RENAME_POSIX_SEMANTICS   0x2u

/* 0 on success, else the Windows error. Renames through a handle on the SOURCE. */
static DWORD posix_rename_w(const wchar_t *wsrc, const wchar_t *wdest) {
#if defined(PROVEN_WIN_RENAME_LEGACY_ONLY)
    /* Test build: behave as Windows before 1809 does, so the fallback path gets run. */
    (void)wsrc; (void)wdest;
    return ERROR_INVALID_PARAMETER;
#else
    size_t name_bytes = wcslen(wdest) * sizeof(WCHAR);
    if (name_bytes > (DWORD)-1 - sizeof(proven_rename_info_ex_t)) return ERROR_FILENAME_EXCED_RANGE;
    DWORD info_size = (DWORD)(sizeof(proven_rename_info_ex_t) + name_bytes);
    proven_rename_info_ex_t *info = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, info_size);
    if (!info) return ERROR_NOT_ENOUGH_MEMORY;
    info->flags = PROVEN_FILE_RENAME_REPLACE_IF_EXISTS | PROVEN_FILE_RENAME_POSIX_SEMANTICS;
    info->root_directory = NULL;
    info->file_name_length = (DWORD)name_bytes;
    memcpy(info->file_name, wdest, name_bytes);

    DWORD e = 0;
    HANDLE h = CreateFileW(wsrc, DELETE | SYNCHRONIZE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        e = GetLastError();
    } else {
        if (!SetFileInformationByHandle(h, (FILE_INFO_BY_HANDLE_CLASS)PROVEN_FILE_RENAME_INFO_EX_CLASS,
                                        info, info_size)) {
            e = GetLastError();
        }
        CloseHandle(h);
    }
    HeapFree(GetProcessHeap(), 0, info);
    return e;
#endif
}

/* The answers that mean "this Windows or this volume does not know the POSIX rename" -
 * the ones, and the only ones, after which MoveFileExW is tried. */
static bool posix_rename_unsupported(DWORD e) {
    return e == ERROR_INVALID_PARAMETER || e == ERROR_INVALID_FUNCTION ||
           e == ERROR_NOT_SUPPORTED || e == ERROR_CALL_NOT_IMPLEMENTED ||
           e == ERROR_INVALID_LEVEL;
}

static proven_sys_fs_rename_result_t rename_denied_reason(const wchar_t *wdest) {
    DWORD attrs = GetFileAttributesW(wdest);
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY)) {
        return PROVEN_SYS_FS_RENAME_DENIED;
    }
    HANDLE probe = CreateFileW(wdest, DELETE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               NULL, OPEN_EXISTING, 0, NULL);
    if (probe != INVALID_HANDLE_VALUE) {
        CloseHandle(probe);
        return PROVEN_SYS_FS_RENAME_BUSY;
    }
    DWORD e = GetLastError();
    if (e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION) return PROVEN_SYS_FS_RENAME_BUSY;
    return PROVEN_SYS_FS_RENAME_DENIED;
}
#endif

proven_sys_fs_rename_result_t proven_sys_fs_rename_checked(const char *src, const char *dest) {
#if defined(_WIN32) || defined(_WIN64)
    wchar_t *wsrc = utf8_to_wide_alloc(src);
    wchar_t *wdest = utf8_to_wide_alloc(dest);
    if (!wsrc || !wdest) {
        if (wsrc) HeapFree(GetProcessHeap(), 0, wsrc);
        if (wdest) HeapFree(GetProcessHeap(), 0, wdest);
        /* Not `false`: that is 0, and 0 is RENAME_OK - a failed conversion reported success. */
        return PROVEN_SYS_FS_RENAME_ERROR;
    }
    /*
     * MOVEFILE_REPLACE_EXISTING, because MoveFileW fails outright when the destination
     * exists - and both whole-file atomic writes rename over their target, so on Windows
     * the FIRST write to a name succeeded and every write after it failed.
     *
     * Deliberately NOT fixed by deleting the destination first: that opens an interval
     * where the name does not exist at all, which is the one thing an atomic replacement
     * exists to prevent, and it destroys the old file if the rename then fails.
     *
     * Deliberately WITHOUT MOVEFILE_COPY_ALLOWED: that flag lets Windows fall back to a
     * copy-and-delete across volumes, which is not atomic and not what a caller asking for
     * an atomic replacement is asking for. Same-volume semantics stay, and a cross-volume
     * move keeps failing rather than silently becoming something weaker.
     *
     * The Windows error is preserved for diagnosis: HeapFree can overwrite the thread's
     * last-error value, so it is saved before the frees and restored after them.
     */
    /*
     * First the POSIX-semantics rename (Windows 10 1809+): it replaces a destination that a
     * reader holds open with delete sharing - as proven_fs_open does - and the reader keeps
     * the old bytes, which is what POSIX rename does. MoveFileExW refuses that case outright
     * (measured on Windows 11, 2026-09-11), so without this an atomic write failed whenever
     * anyone had the file open. Owner's decision: RFC-0008 Decision 2, option (b).
     *
     * Older Windows, and file systems that lack the semantics (FAT, exFAT, many network
     * shares), answer "unsupported" to it - and only then is MoveFileExW tried. Any other
     * answer is the real one and is not retried with a weaker primitive.
     */
    DWORD saved_error = posix_rename_w(wsrc, wdest);
    if (posix_rename_unsupported(saved_error)) {
        saved_error = MoveFileExW(wsrc, wdest, MOVEFILE_REPLACE_EXISTING) ? 0 : GetLastError();
    }
    proven_sys_fs_rename_result_t result = PROVEN_SYS_FS_RENAME_OK;
    if (saved_error == ERROR_SHARING_VIOLATION || saved_error == ERROR_LOCK_VIOLATION) {
        /* The POSIX rename says this plainly when the holder did not allow delete sharing. */
        result = PROVEN_SYS_FS_RENAME_BUSY;
    } else if (saved_error == ERROR_ACCESS_DENIED) {
        /* MoveFileExW says ACCESS_DENIED for "in use" too; the POSIX rename says it for a
         * read-only target. Asking the file settles both. */
        result = rename_denied_reason(wdest);
    } else if (saved_error == ERROR_FILE_NOT_FOUND || saved_error == ERROR_PATH_NOT_FOUND) {
        result = PROVEN_SYS_FS_RENAME_NOT_FOUND;
    } else if (saved_error == ERROR_NOT_SAME_DEVICE) {
        result = PROVEN_SYS_FS_RENAME_CROSS_DEVICE;
    } else if (saved_error != 0) {
        result = PROVEN_SYS_FS_RENAME_ERROR;
    }
    HeapFree(GetProcessHeap(), 0, wsrc);
    HeapFree(GetProcessHeap(), 0, wdest);
    if (saved_error != 0) SetLastError(saved_error);
    return result;
#else
    if (rename(src, dest) == 0) return PROVEN_SYS_FS_RENAME_OK;
    /* POSIX refuses on the DIRECTORY's permissions, not the file's - replacing a
     * read-only file is ordinary here and does not reach this branch at all. */
    if (errno == EACCES || errno == EPERM || errno == EROFS) return PROVEN_SYS_FS_RENAME_DENIED;
    if (errno == EBUSY || errno == ETXTBSY) return PROVEN_SYS_FS_RENAME_BUSY;
    if (errno == ENOENT || errno == ENOTDIR) return PROVEN_SYS_FS_RENAME_NOT_FOUND;
    if (errno == EXDEV) return PROVEN_SYS_FS_RENAME_CROSS_DEVICE;
    return PROVEN_SYS_FS_RENAME_ERROR;
#endif
}

bool proven_sys_fs_rename(const char *src, const char *dest) {
    return proven_sys_fs_rename_checked(src, dest) == PROVEN_SYS_FS_RENAME_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_remove_checked(const char *path) {
#if defined(_WIN32) || defined(_WIN64)
    wchar_t *wpath = utf8_to_wide_alloc(path);
    if (!wpath) return PROVEN_SYS_FS_OPEN_ERROR;
    bool success = DeleteFileW(wpath) != 0;
    DWORD e = success ? 0 : GetLastError();   /* before the free: HeapFree clobbers it */
    if (!success && e == ERROR_ACCESS_DENIED) {
        /* A directory is ACCESS_DENIED to DeleteFileW. POSIX remove() deletes an empty
         * directory, and so does this: RemoveDirectoryW, which also removes a directory
         * symlink or junction itself rather than what it points to. */
        DWORD attr = GetFileAttributesW(wpath);
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
            success = RemoveDirectoryW(wpath) != 0;
            e = success ? 0 : GetLastError();
        }
    }
    HeapFree(GetProcessHeap(), 0, wpath);
    if (success) return PROVEN_SYS_FS_OPEN_OK;
    SetLastError(e);
    /* A read-only file is ACCESS_DENIED here, and that is the case POSIX does not have. */
    if (e == ERROR_ACCESS_DENIED) return PROVEN_SYS_FS_OPEN_DENIED;
    if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return PROVEN_SYS_FS_OPEN_NOT_FOUND;
    if (e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION) return PROVEN_SYS_FS_OPEN_BUSY;
    if (e == ERROR_DIR_NOT_EMPTY) return PROVEN_SYS_FS_OPEN_NOT_EMPTY;
    return PROVEN_SYS_FS_OPEN_ERROR;
#else
    if (remove(path) == 0) return PROVEN_SYS_FS_OPEN_OK;
    /* A directory that still holds entries: ENOTEMPTY, or EEXIST where POSIX allows it. */
    if (errno == ENOTEMPTY || errno == EEXIST) return PROVEN_SYS_FS_OPEN_NOT_EMPTY;
    if (errno == ENOENT || errno == ENOTDIR) return PROVEN_SYS_FS_OPEN_NOT_FOUND;
    if (errno == EACCES || errno == EPERM || errno == EROFS) return PROVEN_SYS_FS_OPEN_DENIED;
    if (errno == EBUSY || errno == ETXTBSY) return PROVEN_SYS_FS_OPEN_BUSY;
    return PROVEN_SYS_FS_OPEN_ERROR;
#endif
}

bool proven_sys_fs_remove(const char *path) {
    return proven_sys_fs_remove_checked(path) == PROVEN_SYS_FS_OPEN_OK;
}

/*
 * Why a path call was refused. The codes are the ones a caller can act on; everything else is
 * ERROR. EXISTS is in the list for the calls that create a name (mkdir, link) - a call for
 * which the platform's "exists" means something else must take it out before coming here.
 */
#if defined(_WIN32) || defined(_WIN64)
static proven_sys_fs_open_result_t path_refusal(DWORD e) {
    if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return PROVEN_SYS_FS_OPEN_NOT_FOUND;
    if (e == ERROR_ACCESS_DENIED || e == ERROR_WRITE_PROTECT) return PROVEN_SYS_FS_OPEN_DENIED;
    if (e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION) return PROVEN_SYS_FS_OPEN_BUSY;
    if (e == ERROR_ALREADY_EXISTS || e == ERROR_FILE_EXISTS) return PROVEN_SYS_FS_OPEN_EXISTS;
    if (e == ERROR_DIR_NOT_EMPTY) return PROVEN_SYS_FS_OPEN_NOT_EMPTY;
    if (e == ERROR_NOT_SAME_DEVICE) return PROVEN_SYS_FS_OPEN_CROSS_DEVICE;
    return PROVEN_SYS_FS_OPEN_ERROR;
}
#else
static proven_sys_fs_open_result_t path_refusal(int e) {
    if (e == ENOENT || e == ENOTDIR) return PROVEN_SYS_FS_OPEN_NOT_FOUND;
    if (e == EACCES || e == EPERM || e == EROFS) return PROVEN_SYS_FS_OPEN_DENIED;
    if (e == EBUSY || e == ETXTBSY) return PROVEN_SYS_FS_OPEN_BUSY;
    if (e == EEXIST) return PROVEN_SYS_FS_OPEN_EXISTS;
    if (e == ENOTEMPTY) return PROVEN_SYS_FS_OPEN_NOT_EMPTY;
    if (e == EXDEV) return PROVEN_SYS_FS_OPEN_CROSS_DEVICE;
    return PROVEN_SYS_FS_OPEN_ERROR;
}
#endif

proven_sys_fs_open_result_t proven_sys_fs_mkdir_checked(const char *path) {
#if defined(_WIN32) || defined(_WIN64)
    wchar_t *wpath = utf8_to_wide_alloc(path);
    if (!wpath) return PROVEN_SYS_FS_OPEN_ERROR;
    bool success = CreateDirectoryW(wpath, NULL) != 0;
    DWORD e = success ? 0 : GetLastError();   /* before the free: HeapFree clobbers it */
    HeapFree(GetProcessHeap(), 0, wpath);
    if (success) return PROVEN_SYS_FS_OPEN_OK;
    SetLastError(e);
    return path_refusal(e);
#else
    if (mkdir(path, 0755) == 0) return PROVEN_SYS_FS_OPEN_OK;
    return path_refusal(errno);
#endif
}

proven_sys_fs_open_result_t proven_sys_fs_mkdir_private(const char *path) {
#if defined(_WIN32) || defined(_WIN64)
    return proven_sys_fs_mkdir_checked(path);
#else
    if (mkdir(path, 0700) == 0) return PROVEN_SYS_FS_OPEN_OK;
    return path_refusal(errno);
#endif
}

bool proven_sys_fs_temp_dir(char *out, size_t cap, size_t *len) {
#if defined(_WIN32) || defined(_WIN64)
    /* GetTempPath2W (Windows 10 20348, 11) differs for services; looked up, as it may not be there. */
    typedef DWORD (WINAPI *temp_path_fn)(DWORD, LPWSTR);
    wchar_t w[MAX_PATH + 2];
    const HMODULE k = GetModuleHandleW(L"kernel32.dll");
    union { FARPROC raw; temp_path_fn fn; } two = { .raw = k ? GetProcAddress(k, "GetTempPath2W") : NULL };
    DWORD n = two.raw ? two.fn((DWORD)(sizeof w / sizeof w[0]), w) : GetTempPathW((DWORD)(sizeof w / sizeof w[0]), w);
    if (n == 0 || n >= sizeof w / sizeof w[0]) return false;
    while (n > 3 && (w[n - 1] == L'\\' || w[n - 1] == L'/')) --n;
    const int k8 = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, w, (int)n, out, (int)(cap > 0x7fffffff ? 0x7fffffff : cap), NULL, NULL);
    if (k8 <= 0) return false;
    *len = (size_t)k8;
    return true;
#else
    const char *d = getenv("TMPDIR");
    if (!d || d[0] != '/') d = "/tmp";
    size_t n = strlen(d);
    while (n > 1 && d[n - 1] == '/') --n;
    if (n > cap) return false;
    memcpy(out, d, n);
    *len = n;
    return true;
#endif
}

bool proven_sys_fs_mkdir(const char *path) {
    return proven_sys_fs_mkdir_checked(path) == PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_rmdir_checked(const char *path) {
#if defined(_WIN32) || defined(_WIN64)
    wchar_t *wpath = utf8_to_wide_alloc(path);
    if (!wpath) return PROVEN_SYS_FS_OPEN_ERROR;
    bool success = RemoveDirectoryW(wpath) != 0;
    DWORD e = success ? 0 : GetLastError();
    HeapFree(GetProcessHeap(), 0, wpath);
    if (success) return PROVEN_SYS_FS_OPEN_OK;
    SetLastError(e);
    return path_refusal(e);
#else
    if (rmdir(path) == 0) return PROVEN_SYS_FS_OPEN_OK;
    /* POSIX lets a directory that is not empty answer EEXIST instead of ENOTEMPTY. */
    if (errno == EEXIST) return PROVEN_SYS_FS_OPEN_NOT_EMPTY;
    return path_refusal(errno);
#endif
}

bool proven_sys_fs_rmdir(const char *path) {
    return proven_sys_fs_rmdir_checked(path) == PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_dir_handle_t proven_sys_fs_dir_open(const char *path) {
#if defined(_WIN32) || defined(_WIN64)
    wchar_t *wpath_orig = utf8_to_wide_alloc(path);
    if (!wpath_orig) return (proven_sys_dir_handle_t){ .internal = NULL };
    
    size_t len = (size_t)lstrlenW(wpath_orig);
    wchar_t *wpath = HeapAlloc(GetProcessHeap(), 0, (len + 3) * sizeof(wchar_t));
    if (!wpath) {
        HeapFree(GetProcessHeap(), 0, wpath_orig);
        return (proven_sys_dir_handle_t){ .internal = NULL };
    }
    lstrcpyW(wpath, wpath_orig);
    lstrcatW(wpath, L"\\*");
    HeapFree(GetProcessHeap(), 0, wpath_orig);

    WIN32_FIND_DATAW *fd = HeapAlloc(GetProcessHeap(), 0, sizeof(WIN32_FIND_DATAW));
    if (!fd) {
        HeapFree(GetProcessHeap(), 0, wpath);
        return (proven_sys_dir_handle_t){ .internal = NULL };
    }

    HANDLE h = FindFirstFileW(wpath, fd);
    HeapFree(GetProcessHeap(), 0, wpath);
    if (h == INVALID_HANDLE_VALUE) {
        HeapFree(GetProcessHeap(), 0, fd);
        return (proven_sys_dir_handle_t){ .internal = NULL };
    }
    // We store the handle and the first result
    struct win_dir { HANDLE h; WIN32_FIND_DATAW fd; bool first; char *utf8_name; size_t utf8_cap; };
    struct win_dir *wd = HeapAlloc(GetProcessHeap(), 0, sizeof(struct win_dir));
    if (!wd) {
        FindClose(h);
        HeapFree(GetProcessHeap(), 0, fd);
        return (proven_sys_dir_handle_t){ .internal = NULL };
    }
    wd->h = h;
    wd->fd = *fd;
    wd->first = true;
    wd->utf8_name = NULL;
    wd->utf8_cap = 0;
    HeapFree(GetProcessHeap(), 0, fd);
    return (proven_sys_dir_handle_t){ .internal = (void*)wd };
#else
    DIR *d = opendir(path);
    return (proven_sys_dir_handle_t){ .internal = (void*)d };
#endif
}

proven_sys_dir_handle_t proven_sys_fs_dir_open_at(proven_sys_dir_handle_t parent, const char *name) {
#if defined(_WIN32) || defined(_WIN64)
    (void)parent; (void)name;
    return (proven_sys_dir_handle_t){ .internal = NULL };
#else
    if (!parent.internal || !name) return (proven_sys_dir_handle_t){ .internal = NULL };
    DIR *pd = (DIR *)parent.internal;
    int pfd = dirfd(pd);
    if (pfd < 0) return (proven_sys_dir_handle_t){ .internal = NULL };

    /* O_NOFOLLOW is the whole point: if `name` is a symlink now (whatever it was when it
     * was listed), the open fails rather than following it out of the tree. */
    int fd = openat(pfd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return (proven_sys_dir_handle_t){ .internal = NULL };

    DIR *d = fdopendir(fd);
    if (!d) { close(fd); return (proven_sys_dir_handle_t){ .internal = NULL }; }
    return (proven_sys_dir_handle_t){ .internal = (void *)d };
#endif
}

bool proven_sys_fs_dir_supports_open_at(void) {
#if defined(_WIN32) || defined(_WIN64)
    return false;
#else
    return true;
#endif
}

bool proven_sys_fs_dir_ids(proven_sys_dir_handle_t handle, unsigned long long *dev, unsigned long long *ino) {
#if defined(_WIN32) || defined(_WIN64)
    (void)handle; (void)dev; (void)ino;
    return false;
#else
    if (!handle.internal) return false;
    DIR *d = (DIR *)handle.internal;
    int fd = dirfd(d);
    if (fd < 0) return false;
    struct stat st;
    if (fstat(fd, &st) != 0) return false;
    if (dev) *dev = (unsigned long long)st.st_dev;
    if (ino) *ino = (unsigned long long)st.st_ino;
    return true;
#endif
}

void proven_sys_fs_dir_close(proven_sys_dir_handle_t handle) {
    if (!handle.internal) return;
#if defined(_WIN32) || defined(_WIN64)
    struct win_dir { HANDLE h; WIN32_FIND_DATAW fd; bool first; char *utf8_name; size_t utf8_cap; } *wd = handle.internal;
    FindClose(wd->h);
    if (wd->utf8_name) HeapFree(GetProcessHeap(), 0, wd->utf8_name);
    HeapFree(GetProcessHeap(), 0, wd);
#else
    closedir((DIR*)handle.internal);
#endif
}

int proven_sys_fs_dir_step(proven_sys_dir_handle_t handle, proven_sys_dir_entry_t *out_entry) {
    if (!handle.internal || !out_entry) return -1;
#if defined(_WIN32) || defined(_WIN64)
    struct win_dir { HANDLE h; WIN32_FIND_DATAW fd; bool first; char *utf8_name; size_t utf8_cap; } *wd = handle.internal;
    if (!wd->first) {
        if (!FindNextFileW(wd->h, &wd->fd)) {
            return (GetLastError() == ERROR_NO_MORE_FILES) ? 0 : -1;
        }
    }
    wd->first = false;

    // Skip . and ..
    while (wd->fd.cFileName[0] == L'.') {
        if (wd->fd.cFileName[1] == L'\0' || (wd->fd.cFileName[1] == L'.' && wd->fd.cFileName[2] == L'\0')) {
            if (!FindNextFileW(wd->h, &wd->fd)) {
                return (GetLastError() == ERROR_NO_MORE_FILES) ? 0 : -1;
            }
            continue;
        }
        break;
    }

    out_entry->is_symlink = (wd->fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    out_entry->is_dir = (wd->fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    out_entry->is_regular = !out_entry->is_dir && !out_entry->is_symlink;
    uint64_t sz = ((uint64_t)wd->fd.nFileSizeHigh << 32) | wd->fd.nFileSizeLow;
    if (sz > (uint64_t)PROVEN_SIZE_MAX) out_entry->size = PROVEN_SIZE_MAX;
    else out_entry->size = (size_t)sz;

    /* Convert back from UTF-16 to UTF-8. WC_ERR_INVALID_CHARS: NTFS allows a lone surrogate
     * in a name, and without the flag it became U+FFFD - a name that, opened, reaches a
     * different file or none (RFC-0009 D-003). Such an entry is reported, not renamed. */
    int required_size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wd->fd.cFileName, -1, NULL, 0, NULL, NULL);
    if (required_size <= 0) {
        if (GetLastError() == ERROR_NO_UNICODE_TRANSLATION) {
            out_entry->name = NULL;
            return 2;
        }
        return -1; // Conversion failed
    } else {
        if (!wd->utf8_name || wd->utf8_cap < (size_t)required_size) {
            if (wd->utf8_name) HeapFree(GetProcessHeap(), 0, wd->utf8_name);
            wd->utf8_name = HeapAlloc(GetProcessHeap(), 0, (size_t)required_size);
            wd->utf8_cap = (size_t)required_size;
        }
        if (wd->utf8_name) {
            int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wd->fd.cFileName, -1, wd->utf8_name, required_size, NULL, NULL);
            if (n <= 0) {
                return -1;
            } else {
                out_entry->name = wd->utf8_name;
            }
        } else {
            return -1; // Allocation failed
        }
    }
    return 1;
#else
    DIR *d = (DIR*)handle.internal;
    struct dirent *entry;
    /* readdir() returns NULL for both end-of-directory and failure. errno is the only
     * thing that tells them apart, and it is only meaningful if we clear it first. */
    errno = 0;
    while ((entry = readdir(d)) != NULL) {
        if (entry->d_name[0] == '.') {
            if (entry->d_name[1] == '\0' || (entry->d_name[1] == '.' && entry->d_name[2] == '\0')) continue;
        }
        out_entry->name = entry->d_name;
        
        struct stat st;
        /*
         * FOLLOW the symlink, the way stat() does.
         *
         * With AT_SYMLINK_NOFOLLOW a symlink pointing at a perfectly ordinary file came
         * back as "not a regular file", while proven_fs_stat on the same path said FILE -
         * so a caller filtering a listing on `type == FILE` skipped files it could open and
         * read. Two answers to the same question is worse than either answer. A dangling
         * link fails the follow and lands in the fallback below, which reports OTHER: it
         * cannot be opened, so calling it a file would be the lie that started this.
         */
#if defined(DT_UNKNOWN) && defined(DT_LNK) && defined(DT_DIR) && defined(DT_REG)
        /*
         * readdir's d_type already says what most entries are (RFC-0009 P-102): it cost two
         * metadata calls per entry to learn it again, about 40% of a listing. Anything d_type
         * names that is not a link is exactly that - no symlink to follow - so a directory or
         * a special file needs no call at all, and a regular file one, for its size. Only a
         * link, or a filesystem that does not fill d_type in (DT_UNKNOWN), takes both.
         */
        unsigned char dt = entry->d_type;
        if (dt == DT_DIR) {
            out_entry->is_symlink = false;
            out_entry->is_dir = true;
            out_entry->is_regular = false;
            out_entry->size = 0;
            return 1;
        }
        if (dt != DT_UNKNOWN && dt != DT_LNK && dt != DT_REG) {
            out_entry->is_symlink = false;   /* a FIFO, socket or device */
            out_entry->is_dir = false;
            out_entry->is_regular = false;
            out_entry->size = 0;
            return 1;
        }
        if (dt == DT_REG) {
            out_entry->is_symlink = false;
        } else
#endif
        {
            struct stat lst;
            out_entry->is_symlink = (fstatat(dirfd(d), entry->d_name, &lst, AT_SYMLINK_NOFOLLOW) == 0) &&
                                    S_ISLNK(lst.st_mode);
        }

        if (fstatat(dirfd(d), entry->d_name, &st, 0) == 0) {
            out_entry->is_dir = S_ISDIR(st.st_mode);
            out_entry->is_regular = S_ISREG(st.st_mode) != 0;
            if (S_ISREG(st.st_mode)) {
                if (st.st_size < 0) out_entry->size = 0;
                else if ((uintmax_t)st.st_size > (uintmax_t)PROVEN_SIZE_MAX) out_entry->size = PROVEN_SIZE_MAX;
                else out_entry->size = (size_t)st.st_size;
            } else {
                out_entry->size = 0;
            }
        } else {
            out_entry->is_dir = false;      // Fallback: we do not know what it is,
            out_entry->is_regular = false;  // so we must not claim it is a file.
            out_entry->size = 0;
        }
        return 1;
    }
    return (errno != 0) ? -1 : 0;
#endif
}

bool proven_sys_fs_dir_next(proven_sys_dir_handle_t handle, proven_sys_dir_entry_t *out_entry) {
    return proven_sys_fs_dir_step(handle, out_entry) == 1;
}

proven_sys_fs_open_result_t proven_sys_fs_chmod_checked(const char *path, unsigned int perms) {
#if defined(_WIN32) || defined(_WIN64)
    wchar_t *wpath = utf8_to_wide_alloc(path);
    if (!wpath) return PROVEN_SYS_FS_OPEN_ERROR;
    DWORD e = 0;
    DWORD attr = GetFileAttributesW(wpath);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        e = GetLastError();
    } else {
        // Logic: If Owner-W (bit 7) is missing, set ReadOnly
        if (!(perms & 0200)) attr |= FILE_ATTRIBUTE_READONLY;
        else attr &= (DWORD)~((DWORD)FILE_ATTRIBUTE_READONLY);
        if (!SetFileAttributesW(wpath, attr)) e = GetLastError();
    }
    HeapFree(GetProcessHeap(), 0, wpath);
    if (e == 0) return PROVEN_SYS_FS_OPEN_OK;
    SetLastError(e);
    return path_refusal(e);
#else
    if (chmod(path, perms) == 0) return PROVEN_SYS_FS_OPEN_OK;
    return path_refusal(errno);
#endif
}

bool proven_sys_fs_chmod(const char *path, unsigned int perms) {
    return proven_sys_fs_chmod_checked(path, perms) == PROVEN_SYS_FS_OPEN_OK;
}

bool proven_sys_fs_fchmod(proven_sys_file_handle_t handle, unsigned int perms) {
#if defined(_WIN32) || defined(_WIN64)
    if (!handle.handle) return false;
    HANDLE h = (HANDLE)handle.handle;
    FILE_BASIC_INFO info;
    if (!GetFileInformationByHandleEx(h, FileBasicInfo, &info, sizeof info)) return false;

    /* Same mapping as the pathname form: the owner-write bit is the only one Windows
     * has anywhere to put. This is not an ACL and does not pretend to be one. */
    if (!(perms & 0200u)) info.FileAttributes |= FILE_ATTRIBUTE_READONLY;
    else info.FileAttributes &= (DWORD)~((DWORD)FILE_ATTRIBUTE_READONLY);
    if (info.FileAttributes == 0) info.FileAttributes = FILE_ATTRIBUTE_NORMAL;

    return SetFileInformationByHandle(h, FileBasicInfo, &info, sizeof info) != 0;
#else
    if (handle.fd < 0) return false;
    return fchmod(handle.fd, (mode_t)perms) == 0;
#endif
}

proven_sys_fs_open_result_t proven_sys_fs_lock_checked(proven_sys_file_handle_t handle, int type, bool wait) {
#if defined(_WIN32) || defined(_WIN64)
    if (!handle.handle) return PROVEN_SYS_FS_OPEN_ERROR;
    HANDLE h = (HANDLE)handle.handle;
    OVERLAPPED ov = {0};
    DWORD flags = (type == 1) ? LOCKFILE_EXCLUSIVE_LOCK : 0;
    if (!wait) flags |= LOCKFILE_FAIL_IMMEDIATELY;

    if (type == 2) {
        return UnlockFileEx(h, 0, 0xFFFFFFFF, 0xFFFFFFFF, &ov) != 0 ? PROVEN_SYS_FS_OPEN_OK : PROVEN_SYS_FS_OPEN_ERROR;
    }
    if (LockFileEx(h, flags, 0, 0xFFFFFFFF, 0xFFFFFFFF, &ov) != 0) return PROVEN_SYS_FS_OPEN_OK;
    /* With LOCKFILE_FAIL_IMMEDIATELY a lock someone else holds is ERROR_LOCK_VIOLATION. */
    return GetLastError() == ERROR_LOCK_VIOLATION ? PROVEN_SYS_FS_OPEN_BUSY : PROVEN_SYS_FS_OPEN_ERROR;
#else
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
#endif
}

bool proven_sys_fs_lock(proven_sys_file_handle_t handle, int type, bool wait) {
    return proven_sys_fs_lock_checked(handle, type, wait) == PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_stat_result_t proven_sys_fs_stat_checked(const char *path, proven_sys_fs_stat_t *out_stat) {
    if (!path || !out_stat) return PROVEN_SYS_FS_STAT_ERROR;
#if defined(_WIN32) || defined(_WIN64)
    wchar_t *wpath = utf8_to_wide_alloc(path);
    if (!wpath) return PROVEN_SYS_FS_STAT_ERROR;
    
    // We use CreateFileW + GetFileInformationByHandle to get Volume/File ID for identity
    // FILE_FLAG_BACKUP_SEMANTICS is required to open directories
    HANDLE h = CreateFileW(wpath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    /* Read the error BEFORE the free. HeapFree can overwrite the thread's last-error value,
     * and "the file is not there" would then be indistinguishable from "the lookup failed" -
     * which is the whole distinction this function exists to make. A missing target
     * misreported as a failed lookup makes internal_write_file_atomic refuse to create a
     * file it should have created. */
    DWORD open_error = (h == INVALID_HANDLE_VALUE) ? GetLastError() : 0;
    HeapFree(GetProcessHeap(), 0, wpath);
    if (h == INVALID_HANDLE_VALUE) {
        return (open_error == ERROR_FILE_NOT_FOUND || open_error == ERROR_PATH_NOT_FOUND ||
                open_error == ERROR_INVALID_NAME)
            ? PROVEN_SYS_FS_STAT_NOT_FOUND : PROVEN_SYS_FS_STAT_ERROR;
    }

    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(h, &info)) {
        CloseHandle(h);
        return PROVEN_SYS_FS_STAT_ERROR;
    }
    CloseHandle(h);

    out_stat->is_dir = (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    out_stat->is_regular = !out_stat->is_dir &&
        (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0;
    if (out_stat->is_dir) {
        out_stat->size = 0;
    } else {
        uint64_t sz = ((uint64_t)info.nFileSizeHigh << 32) | info.nFileSizeLow;
        if (sz > (uint64_t)PROVEN_SIZE_MAX) return PROVEN_SYS_FS_STAT_ERROR;
        out_stat->size = (size_t)sz;
    }
    out_stat->mode = out_stat->is_dir ? 0755u : 0644u;
    if (info.dwFileAttributes & FILE_ATTRIBUTE_READONLY) out_stat->mode &= (unsigned int)~0222u;
    
    // Convert FILETIME to Unix timestamp. Pre-1970 values are represented
    // as negative seconds instead of underflowing the unsigned subtraction.
    ULARGE_INTEGER ull;
    ull.LowPart = info.ftLastWriteTime.dwLowDateTime;
    ull.HighPart = info.ftLastWriteTime.dwHighDateTime;
    if (ull.QuadPart < 116444736000000000ULL) {
        out_stat->mtime = -(long long)((116444736000000000ULL - ull.QuadPart + 9999999ULL) / 10000000ULL);
    } else {
        out_stat->mtime = (long long)((ull.QuadPart - 116444736000000000ULL) / 10000000ULL);
    }
    /* 1970 is a whole second of FILETIME: the part below one is the same on both sides of it. */
    out_stat->mtime_ns = (unsigned int)(ull.QuadPart % 10000000ULL) * 100u;

    out_stat->dev = (unsigned long long)info.dwVolumeSerialNumber;
    out_stat->ino = ((unsigned long long)info.nFileIndexHigh << 32) | (unsigned long long)info.nFileIndexLow;
    out_stat->uid = 0;   /* Windows has no POSIX uid/gid; see proven_fs_stat_t docs */
    out_stat->gid = 0;
    return PROVEN_SYS_FS_STAT_OK;
#else
    struct stat st;
    if (stat(path, &st) != 0) {
        /* "It is not there" and "I could not find out" are different answers, and a caller
         * about to overwrite a file needs them apart. */
        return (errno == ENOENT || errno == ENOTDIR)
            ? PROVEN_SYS_FS_STAT_NOT_FOUND : PROVEN_SYS_FS_STAT_ERROR;
    }
    
    if (S_ISREG(st.st_mode)) {
        if (st.st_size < 0) return PROVEN_SYS_FS_STAT_ERROR;
        if ((uintmax_t)st.st_size > (uintmax_t)PROVEN_SIZE_MAX) return PROVEN_SYS_FS_STAT_ERROR;
        out_stat->size = (size_t)st.st_size;
    } else {
        out_stat->size = 0;
    }
    
    out_stat->is_dir = S_ISDIR(st.st_mode);
    out_stat->is_regular = S_ISREG(st.st_mode) != 0;
    out_stat->mode = (unsigned int)st.st_mode;
    out_stat->mtime = (long long)st.st_mtime;
#if defined(__APPLE__)
    out_stat->mtime_ns = (unsigned int)st.st_mtimespec.tv_nsec;
#else
    out_stat->mtime_ns = (unsigned int)st.st_mtim.tv_nsec;
#endif
    out_stat->dev = (unsigned long long)st.st_dev;
    out_stat->ino = (unsigned long long)st.st_ino;
    out_stat->uid = (unsigned long long)st.st_uid;
    out_stat->gid = (unsigned long long)st.st_gid;
    return PROVEN_SYS_FS_STAT_OK;
#endif
}

bool proven_sys_fs_stat(const char *path, proven_sys_fs_stat_t *out_stat) {
    return proven_sys_fs_stat_checked(path, out_stat) == PROVEN_SYS_FS_STAT_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_link_checked(const char *oldpath, const char *newpath) {
#if defined(_WIN32) || defined(_WIN64)
    wchar_t *wold = utf8_to_wide_alloc(oldpath);
    wchar_t *wnew = utf8_to_wide_alloc(newpath);
    if (!wold || !wnew) {
        if (wold) HeapFree(GetProcessHeap(), 0, wold);
        if (wnew) HeapFree(GetProcessHeap(), 0, wnew);
        return PROVEN_SYS_FS_OPEN_ERROR;
    }
    bool success = CreateHardLinkW(wnew, wold, NULL) != 0;
    DWORD e = success ? 0 : GetLastError();
    HeapFree(GetProcessHeap(), 0, wold);
    HeapFree(GetProcessHeap(), 0, wnew);
    if (success) return PROVEN_SYS_FS_OPEN_OK;
    SetLastError(e);
    return path_refusal(e);
#else
    if (link(oldpath, newpath) == 0) return PROVEN_SYS_FS_OPEN_OK;
    return path_refusal(errno);
#endif
}

bool proven_sys_fs_link(const char *oldpath, const char *newpath) {
    return proven_sys_fs_link_checked(oldpath, newpath) == PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_symlink_checked(const char *target, const char *linkpath) {
#if defined(_WIN32) || defined(_WIN64)
    wchar_t *wtarget = utf8_to_wide_plain(target);   /* stored as written, never made absolute */
    wchar_t *wlink = utf8_to_wide_alloc(linkpath);
    if (!wtarget || !wlink) {
        if (wtarget) HeapFree(GetProcessHeap(), 0, wtarget);
        if (wlink) HeapFree(GetProcessHeap(), 0, wlink);
        return PROVEN_SYS_FS_OPEN_ERROR;
    }
    for (wchar_t *p = wtarget; *p; ++p) {
        if (*p == L'/') *p = L'\\';
    }

    /* Where the link will look: an absolute target as it is; a relative one from the directory
     * that will hold the link. The probe is built in UTF-8 and handed to utf8_to_wide_alloc,
     * which normalises it with GetFullPathNameW BEFORE adding any \\?\ prefix - a \\?\ path
     * is taken literally, so joining a relative "..\\dir" onto an already-prefixed long link
     * path made the probe fail and a directory get a FILE link (code review). */
    bool absolute = target[0] == '\\' || target[0] == '/' || (target[0] && target[1] == ':');
    char *joined = NULL;
    const char *probe8 = target;
    if (!absolute) {
        size_t dir_len = strlen(linkpath);
        while (dir_len > 0 && linkpath[dir_len - 1] != '\\' && linkpath[dir_len - 1] != '/' && linkpath[dir_len - 1] != ':') --dir_len;
        size_t t_len = strlen(target);
        joined = (char *)HeapAlloc(GetProcessHeap(), 0, dir_len + t_len + 1);
        if (!joined) {
            HeapFree(GetProcessHeap(), 0, wtarget);
            HeapFree(GetProcessHeap(), 0, wlink);
            return PROVEN_SYS_FS_OPEN_ERROR;
        }
        memcpy(joined, linkpath, dir_len);
        memcpy(joined + dir_len, target, t_len + 1);
        probe8 = joined;
    }
    wchar_t *probe = utf8_to_wide_alloc(probe8);
    DWORD attrs = probe ? GetFileAttributesW(probe) : INVALID_FILE_ATTRIBUTES;
    if (probe) HeapFree(GetProcessHeap(), 0, probe);
    DWORD flags = (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY))
                      ? SYMBOLIC_LINK_FLAG_DIRECTORY : 0;

    /* ALLOW_UNPRIVILEGED_CREATE lets Developer Mode create links without elevation. Windows
     * before 10 1703 rejects the flag itself as an invalid parameter; retry without it. */
    bool ok = CreateSymbolicLinkW(wlink, wtarget, flags | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE) != 0;
    DWORD e = ok ? 0 : GetLastError();
    if (!ok && e == ERROR_INVALID_PARAMETER) {
        ok = CreateSymbolicLinkW(wlink, wtarget, flags) != 0;
        e = ok ? 0 : GetLastError();
    }
    if (joined) HeapFree(GetProcessHeap(), 0, joined);
    HeapFree(GetProcessHeap(), 0, wtarget);
    HeapFree(GetProcessHeap(), 0, wlink);
    if (ok) return PROVEN_SYS_FS_OPEN_OK;
    SetLastError(e);
    if (e == ERROR_PRIVILEGE_NOT_HELD || e == ERROR_ACCESS_DENIED) return PROVEN_SYS_FS_OPEN_DENIED;
    if (e == ERROR_PATH_NOT_FOUND) return PROVEN_SYS_FS_OPEN_NOT_FOUND;
    return PROVEN_SYS_FS_OPEN_ERROR;
#else
    if (symlink(target, linkpath) == 0) return PROVEN_SYS_FS_OPEN_OK;
    if (errno == ENOENT || errno == ENOTDIR) return PROVEN_SYS_FS_OPEN_NOT_FOUND;
    if (errno == EACCES || errno == EPERM || errno == EROFS) return PROVEN_SYS_FS_OPEN_DENIED;
    return PROVEN_SYS_FS_OPEN_ERROR;
#endif
}

bool proven_sys_fs_symlink(const char *target, const char *linkpath) {
    return proven_sys_fs_symlink_checked(target, linkpath) == PROVEN_SYS_FS_OPEN_OK;
}

#if !defined(_WIN32) && !defined(_WIN64)
#include <sys/mman.h>
#endif

proven_sys_mmap_res_t proven_sys_fs_create(proven_sys_file_handle_t handle, size_t offset, size_t size, int prot, int flags) {
    proven_sys_mmap_res_t res = { .ptr = NULL, .internal_handle = NULL };
#if defined(_WIN32) || defined(_WIN64)
    if (!handle.handle) return res;
    HANDLE hFile = (HANDLE)handle.handle;
    DWORD flProtect = 0;
    DWORD dwAccess = 0;

    if (prot & 0x02) { // Write
        flProtect = PAGE_READWRITE;
        dwAccess = FILE_MAP_WRITE;
    } else {
        flProtect = PAGE_READONLY;
        dwAccess = FILE_MAP_READ;
    }

    if (flags & 0x01) { // Private (Copy on write)
        flProtect = PAGE_WRITECOPY;
        dwAccess = FILE_MAP_COPY;
    }

    // Windows requires a separate Mapping object
    HANDLE hMap = CreateFileMappingW(hFile, NULL, flProtect, 0, 0, NULL);
    if (!hMap) return res;

    uint64_t map_offset = (uint64_t)offset;
    void *ptr = MapViewOfFile(hMap, dwAccess,
                              (DWORD)(map_offset >> 32),
                              (DWORD)(map_offset & UINT64_C(0xFFFFFFFF)),
                              size);
    if (!ptr) {
        CloseHandle(hMap);
        return res;
    }

    res.ptr = ptr;
    res.internal_handle = (void*)hMap;
    return res;
#else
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
#endif
}

size_t proven_sys_fs_mmap_offset_granularity(void) {
#if defined(_WIN32) || defined(_WIN64)
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    return (size_t)info.dwAllocationGranularity;
#else
    long page_size = sysconf(_SC_PAGESIZE);
    if (page_size <= 0) {
        page_size = 4096;
    }
    return (size_t)page_size;
#endif
}

bool proven_sys_fs_destroy(void *ptr, size_t size, void *internal_handle) {
#if defined(_WIN32) || defined(_WIN64)
    (void)size;
    UnmapViewOfFile(ptr);
    if (internal_handle) CloseHandle((HANDLE)internal_handle);
    return true;
#else
    (void)internal_handle;
    return munmap(ptr, size) == 0;
#endif
}

bool proven_sys_fs_sync(void *ptr, size_t size) {
#if defined(_WIN32) || defined(_WIN64)
    return FlushViewOfFile(ptr, size) != 0;
#else
    return msync(ptr, size, MS_SYNC) == 0;
#endif
}
