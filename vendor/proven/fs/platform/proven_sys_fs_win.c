/* SPDX-License-Identifier: MIT */
/* proven_sys_fs.h on Windows; proven_sys_fs.c is the same on POSIX systems. */
#if defined(_WIN32) || defined(_WIN64)

#include "proven_sys_fs.h"
#include <sys/stat.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winternl.h>                  /* UNICODE_STRING, OBJECT_ATTRIBUTES: the calls under a handle */
#include <aclapi.h>                    /* GetSecurityInfo: owner-only files */
#if defined(_MSC_VER)
#pragma comment(lib, "advapi32.lib")   /* mingw-w64 links it by default */
#endif
#include <string.h>
#include <direct.h>
#include <io.h>

// Internal helper for UTF-8 to Wide conversion on Windows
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

    /* Asked twice: another thread may change the current directory in between. */
    const DWORD put = GetFullPathNameW(tmp, full_len, dst, NULL);
    HeapFree(GetProcessHeap(), 0, tmp);
    if (put == 0 || put >= full_len) {
        HeapFree(GetProcessHeap(), 0, dst);
        return NULL;
    }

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
        }
        HeapFree(GetProcessHeap(), 0, dst);
        return prefixed;
    }

    return dst;
}

wchar_t *proven_sys_fs_win_path(const char *path) { return utf8_to_wide_alloc(path); }

/* Why an open failed, from the system's number. */
static bool win_no_space(DWORD e) {
    return e == ERROR_DISK_FULL || e == ERROR_HANDLE_DISK_FULL;
}

static proven_sys_fs_open_result_t open_reason(DWORD e) {
    if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return PROVEN_SYS_FS_OPEN_NOT_FOUND;
    if (e == ERROR_ACCESS_DENIED) return PROVEN_SYS_FS_OPEN_DENIED;
    if (e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION) return PROVEN_SYS_FS_OPEN_BUSY;
    if (e == ERROR_FILE_EXISTS || e == ERROR_ALREADY_EXISTS) return PROVEN_SYS_FS_OPEN_EXISTS;
    if (win_no_space(e)) return PROVEN_SYS_FS_OPEN_NO_SPACE;
    return PROVEN_SYS_FS_OPEN_ERROR;
}

/* Owner-only (RFC-0070 P2): the process's user, SYSTEM, and a descriptor naming the user as owner
 * with a protected DACL that allows those two full control - inherited by files and directories
 * made inside, for a directory. Measured on Windows 11 (2026-12-11): an elevated session's default
 * owner is Administrators, so the owner is named here; CreateFileW, CreateDirectoryW and NtCreateFile
 * apply the descriptor only when they create, and leave an existing file's alone. */
typedef struct {
    SECURITY_DESCRIPTOR sd;
    union { TOKEN_USER tu; BYTE raw[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]; } user;
    BYTE system[SECURITY_MAX_SID_SIZE];
    union { ACL acl; BYTE raw[sizeof(ACL) + 2 * (sizeof(ACCESS_ALLOWED_ACE) + SECURITY_MAX_SID_SIZE)]; } dacl;
} pv_owner_only_t;

static bool pv_sids(pv_owner_only_t *o) {
    HANDLE tok = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    DWORD n = 0;
    const bool got = GetTokenInformation(tok, TokenUser, o->user.raw, (DWORD)sizeof o->user.raw, &n) != 0;
    CloseHandle(tok);
    DWORD sz = (DWORD)sizeof o->system;
    return got && CreateWellKnownSid(WinLocalSystemSid, NULL, o->system, &sz) != 0;
}

static SECURITY_DESCRIPTOR *pv_owner_only_sd(pv_owner_only_t *o, bool dir) {
    if (!pv_sids(o)) return NULL;
    const DWORD inherit = dir ? (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE) : 0;
    if (!InitializeAcl(&o->dacl.acl, (DWORD)sizeof o->dacl.raw, ACL_REVISION) ||
        !AddAccessAllowedAceEx(&o->dacl.acl, ACL_REVISION, inherit, FILE_ALL_ACCESS, o->user.tu.User.Sid) ||
        !AddAccessAllowedAceEx(&o->dacl.acl, ACL_REVISION, inherit, FILE_ALL_ACCESS, (PSID)o->system) ||
        !InitializeSecurityDescriptor(&o->sd, SECURITY_DESCRIPTOR_REVISION) ||
        !SetSecurityDescriptorOwner(&o->sd, o->user.tu.User.Sid, FALSE) ||
        !SetSecurityDescriptorDacl(&o->sd, TRUE, &o->dacl.acl, FALSE) ||
        !SetSecurityDescriptorControl(&o->sd, SE_DACL_PROTECTED, SE_DACL_PROTECTED)) return NULL;
    return &o->sd;
}

/* The check, on an owner and a DACL read from the object. Fails closed: no DACL (everyone), an owner
 * other than the user, an allow entry giving another SID any access, or an entry of a type not known. */
static bool pv_judge(PSID owner, PACL dacl) {
    pv_owner_only_t o;
    if (!pv_sids(&o) || !owner || !dacl || !EqualSid(owner, o.user.tu.User.Sid)) return false;
    for (DWORD i = 0; i < dacl->AceCount; ++i) {
        void *ace = NULL;
        if (!GetAce(dacl, i, &ace)) return false;
        const ACE_HEADER *h = (const ACE_HEADER *)ace;
        if (h->AceFlags & INHERIT_ONLY_ACE) continue;                 /* for what is made inside, not this */
        switch (h->AceType) {
            case ACCESS_DENIED_ACE_TYPE: case ACCESS_DENIED_OBJECT_ACE_TYPE:
            case ACCESS_DENIED_CALLBACK_ACE_TYPE: case ACCESS_DENIED_CALLBACK_OBJECT_ACE_TYPE:
                continue;                                             /* takes away, never gives */
            case ACCESS_ALLOWED_ACE_TYPE: {
                const ACCESS_ALLOWED_ACE *a = (const ACCESS_ALLOWED_ACE *)ace;
                PSID sid = (PSID)&a->SidStart;
                if (a->Mask != 0 && !EqualSid(sid, o.user.tu.User.Sid) && !EqualSid(sid, (PSID)o.system)) return false;
                continue;
            }
            default:
                return false;
        }
    }
    return true;
}

static proven_sys_fs_open_result_t pv_judge_handle(HANDLE h, bool *out) {
    PSID owner = NULL;
    PACL dacl = NULL;
    PSECURITY_DESCRIPTOR sd = NULL;
    DWORD e = GetSecurityInfo(h, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                              &owner, NULL, &dacl, NULL, &sd);
    if (e == ERROR_ACCESS_DENIED) {
        /* A handle opened without READ_CONTROL (append-only, attributes-only): a second handle to the
         * same file, asking for nothing else. */
        HANDLE r = ReOpenFile(h, READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0);
        if (r == INVALID_HANDLE_VALUE) return open_reason(GetLastError());
        e = GetSecurityInfo(r, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                            &owner, NULL, &dacl, NULL, &sd);
        CloseHandle(r);
    }
    if (e != ERROR_SUCCESS) return open_reason(e);
    *out = pv_judge(owner, dacl);
    LocalFree(sd);
    return PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_file_handle_t proven_sys_fs_open_checked(const char *path, int flags,
                                                    proven_sys_fs_open_result_t *out_reason) {
    proven_sys_fs_open_result_t reason = PROVEN_SYS_FS_OPEN_OK;
    if (!path) {
        if (out_reason) *out_reason = PROVEN_SYS_FS_OPEN_ERROR;
        return (proven_sys_file_handle_t){ .handle = NULL };
    }
    wchar_t *wpath = utf8_to_wide_alloc(path);
    if (!wpath) {
        if (out_reason) *out_reason = PROVEN_SYS_FS_OPEN_ERROR;
        return (proven_sys_file_handle_t){ .handle = NULL };
    }

    DWORD access = 0;
    if (flags & PROVEN_SYS_FS_PROBE) access |= FILE_READ_ATTRIBUTES;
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

    pv_owner_only_t oo;
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, FALSE };
    if (flags & PROVEN_SYS_FS_OWNER_ONLY) {
        sa.lpSecurityDescriptor = pv_owner_only_sd(&oo, false);
        if (!sa.lpSecurityDescriptor) {
            HeapFree(GetProcessHeap(), 0, wpath);
            if (out_reason) *out_reason = PROVEN_SYS_FS_OPEN_ERROR;
            return (proven_sys_file_handle_t){ .handle = NULL };
        }
    }
    HANDLE h = CreateFileW(wpath, access, share, sa.lpSecurityDescriptor ? &sa : NULL, disposition, FILE_ATTRIBUTE_NORMAL, NULL);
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
}

proven_sys_file_handle_t proven_sys_fs_open_nameless(const char *dir, proven_sys_fs_open_result_t *reason, bool *unknown) {
    *unknown = true;
    *reason = PROVEN_SYS_FS_OPEN_ERROR;
    (void)dir;
    return (proven_sys_file_handle_t){ .handle = NULL };
}

proven_sys_file_handle_t proven_sys_fs_open_vanishing(const char *path, proven_sys_fs_open_result_t *reason) {
    *reason = PROVEN_SYS_FS_OPEN_ERROR;
    wchar_t *wpath = utf8_to_wide_alloc(path);
    if (!wpath) return (proven_sys_file_handle_t){ .handle = NULL };
    const HANDLE h = CreateFileW(wpath, GENERIC_READ | GENERIC_WRITE | DELETE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    const DWORD open_error = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    HeapFree(GetProcessHeap(), 0, wpath);
    *reason = h == INVALID_HANDLE_VALUE ? open_reason(open_error) : PROVEN_SYS_FS_OPEN_OK;
    return (proven_sys_file_handle_t){ .handle = h == INVALID_HANDLE_VALUE ? NULL : (void *)h };
}

proven_sys_file_handle_t proven_sys_fs_open(const char *path, int flags) {
    return proven_sys_fs_open_checked(path, flags, NULL);
}

proven_err_t proven_sys_fs_close_checked(proven_sys_file_handle_t handle) {
    if (!handle.handle) return PROVEN_ERR_INVALID_ARG;
    if (CloseHandle((HANDLE)handle.handle) == 0) {
        return win_no_space(GetLastError()) ? PROVEN_ERR_NO_SPACE : PROVEN_ERR_IO;
    }
    return PROVEN_OK;
}

bool proven_sys_fs_close(proven_sys_file_handle_t handle) {
    return proven_sys_fs_close_checked(handle) == PROVEN_OK;
}

proven_sys_result_size_t proven_sys_fs_read(proven_sys_file_handle_t handle, void *buf, size_t size) {
    if (!handle.handle) return (proven_sys_result_size_t){ PROVEN_ERR_INVALID_ARG, 0 };
    if (size > 0 && !buf) return (proven_sys_result_size_t){ PROVEN_ERR_INVALID_ARG, 0 };
    if (size == 0) return (proven_sys_result_size_t){ PROVEN_OK, 0 };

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
}

proven_sys_result_size_t proven_sys_fs_write(proven_sys_file_handle_t handle, const void *buf, size_t size) {
    if (!handle.handle) return (proven_sys_result_size_t){ PROVEN_ERR_INVALID_ARG, 0 };
    if (size > 0 && !buf) return (proven_sys_result_size_t){ PROVEN_ERR_INVALID_ARG, 0 };
    if (size == 0) return (proven_sys_result_size_t){ PROVEN_OK, 0 };

    HANDLE h = (HANDLE)handle.handle;
    DWORD to_write = (size > 0x7FFFFFFF) ? 0x7FFFFFFF : (DWORD)size;
    DWORD written = 0;
    if (WriteFile(h, buf, to_write, &written, NULL)) {
        if (written == 0) return (proven_sys_result_size_t){ PROVEN_ERR_IO, 0 };
        return (proven_sys_result_size_t){ PROVEN_OK, (size_t)written };
    } else {
        return (proven_sys_result_size_t){ win_no_space(GetLastError()) ? PROVEN_ERR_NO_SPACE : PROVEN_ERR_IO, 0 };
    }
}

proven_sys_result_size_t proven_sys_fs_size(proven_sys_file_handle_t handle) {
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
}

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
                           NULL, OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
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

proven_sys_fs_rename_result_t proven_sys_fs_rename_checked(const char *src, const char *dest) {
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
    } else if (win_no_space(saved_error)) {
        result = PROVEN_SYS_FS_RENAME_NO_SPACE;
    } else if (saved_error != 0) {
        result = PROVEN_SYS_FS_RENAME_ERROR;
    }
    HeapFree(GetProcessHeap(), 0, wsrc);
    HeapFree(GetProcessHeap(), 0, wdest);
    if (saved_error != 0) SetLastError(saved_error);
    return result;
}

bool proven_sys_fs_rename(const char *src, const char *dest) {
    return proven_sys_fs_rename_checked(src, dest) == PROVEN_SYS_FS_RENAME_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_remove_checked(const char *path) {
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
}

bool proven_sys_fs_remove(const char *path) {
    return proven_sys_fs_remove_checked(path) == PROVEN_SYS_FS_OPEN_OK;
}

/*
 * Why a path call was refused. The codes are the ones a caller can act on; everything else is
 * ERROR. EXISTS is in the list for the calls that create a name (mkdir, link) - a call for
 * which the platform's "exists" means something else must take it out before coming here.
 */
static proven_sys_fs_open_result_t path_refusal(DWORD e) {
    if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return PROVEN_SYS_FS_OPEN_NOT_FOUND;
    if (e == ERROR_ACCESS_DENIED || e == ERROR_WRITE_PROTECT) return PROVEN_SYS_FS_OPEN_DENIED;
    if (e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION) return PROVEN_SYS_FS_OPEN_BUSY;
    if (e == ERROR_ALREADY_EXISTS || e == ERROR_FILE_EXISTS) return PROVEN_SYS_FS_OPEN_EXISTS;
    if (e == ERROR_DIR_NOT_EMPTY) return PROVEN_SYS_FS_OPEN_NOT_EMPTY;
    if (e == ERROR_NOT_SAME_DEVICE) return PROVEN_SYS_FS_OPEN_CROSS_DEVICE;
    if (win_no_space(e)) return PROVEN_SYS_FS_OPEN_NO_SPACE;
    return PROVEN_SYS_FS_OPEN_ERROR;
}

proven_sys_fs_open_result_t proven_sys_fs_mkdir_checked(const char *path) {
    wchar_t *wpath = utf8_to_wide_alloc(path);
    if (!wpath) return PROVEN_SYS_FS_OPEN_ERROR;
    bool success = CreateDirectoryW(wpath, NULL) != 0;
    DWORD e = success ? 0 : GetLastError();   /* before the free: HeapFree clobbers it */
    HeapFree(GetProcessHeap(), 0, wpath);
    if (success) return PROVEN_SYS_FS_OPEN_OK;
    SetLastError(e);
    return path_refusal(e);
}

proven_sys_fs_open_result_t proven_sys_fs_mkdir_private(const char *path) {
    return proven_sys_fs_mkdir_checked(path);
}

proven_sys_fs_open_result_t proven_sys_fs_mkdir_owner_only(const char *path) {
    pv_owner_only_t oo;
    SECURITY_ATTRIBUTES sa = { sizeof sa, pv_owner_only_sd(&oo, true), FALSE };
    if (!sa.lpSecurityDescriptor) return PROVEN_SYS_FS_OPEN_ERROR;
    wchar_t *wpath = utf8_to_wide_alloc(path);
    if (!wpath) return PROVEN_SYS_FS_OPEN_ERROR;
    const bool success = CreateDirectoryW(wpath, &sa) != 0;
    const DWORD e = success ? 0 : GetLastError();
    HeapFree(GetProcessHeap(), 0, wpath);
    if (success) return PROVEN_SYS_FS_OPEN_OK;
    SetLastError(e);
    return path_refusal(e);
}

proven_sys_fs_open_result_t proven_sys_fs_make_owner_only(const char *path) {
    wchar_t *wpath = utf8_to_wide_alloc(path);
    if (!wpath) return PROVEN_SYS_FS_OPEN_ERROR;
    const DWORD a = GetFileAttributesW(wpath);
    pv_owner_only_t oo;
    SECURITY_DESCRIPTOR *sd = a == INVALID_FILE_ATTRIBUTES ? NULL : pv_owner_only_sd(&oo, (a & FILE_ATTRIBUTE_DIRECTORY) != 0);
    DWORD e = a == INVALID_FILE_ATTRIBUTES ? GetLastError() : sd ? (DWORD)0 : (DWORD)ERROR_INVALID_FUNCTION;
    /* SetFileSecurityW sets this one object: unlike SetNamedSecurityInfoW it does not carry the new
     * entries down into what a directory holds (measured 2026-12-11), as chmod does not. */
    if (e == 0 && !SetFileSecurityW(wpath, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION |
                                    PROTECTED_DACL_SECURITY_INFORMATION, sd)) e = GetLastError();
    HeapFree(GetProcessHeap(), 0, wpath);
    if (e == 0) return PROVEN_SYS_FS_OPEN_OK;
    SetLastError(e);
    return open_reason(e);
}

proven_sys_fs_open_result_t proven_sys_fs_is_owner_only(proven_sys_file_handle_t handle, bool *out) {
    *out = false;
    return pv_judge_handle((HANDLE)handle.handle, out);
}

proven_sys_fs_open_result_t proven_sys_fs_path_is_owner_only(const char *path, bool *out) {
    *out = false;
    wchar_t *wpath = utf8_to_wide_alloc(path);
    if (!wpath) return PROVEN_SYS_FS_OPEN_ERROR;
    HANDLE h = CreateFileW(wpath, READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    const DWORD e = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    HeapFree(GetProcessHeap(), 0, wpath);
    if (h == INVALID_HANDLE_VALUE) return open_reason(e);
    const proven_sys_fs_open_result_t r = pv_judge_handle(h, out);
    CloseHandle(h);
    return r;
}

bool proven_sys_fs_temp_dir(char *out, size_t cap, size_t *len) {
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
}

bool proven_sys_fs_mkdir(const char *path) {
    return proven_sys_fs_mkdir_checked(path) == PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_rmdir_checked(const char *path) {
    wchar_t *wpath = utf8_to_wide_alloc(path);
    if (!wpath) return PROVEN_SYS_FS_OPEN_ERROR;
    bool success = RemoveDirectoryW(wpath) != 0;
    DWORD e = success ? 0 : GetLastError();
    HeapFree(GetProcessHeap(), 0, wpath);
    if (success) return PROVEN_SYS_FS_OPEN_OK;
    SetLastError(e);
    return path_refusal(e);
}

bool proven_sys_fs_rmdir(const char *path) {
    return proven_sys_fs_rmdir_checked(path) == PROVEN_SYS_FS_OPEN_OK;
}

static void pv_split(long long q, long long *sec, unsigned int *ns) {
    const long long d = q - 116444736000000000LL;
    long long s = d / 10000000LL, r = d % 10000000LL;
    if (r < 0) { r += 10000000LL; s -= 1; }
    *sec = s;
    *ns = (unsigned int)r * 100u;
}

static bool pv_weq_ci(const wchar_t *a, const wchar_t *b) {
    while (*a && *b) {
        wchar_t ca = (*a >= L'a' && *a <= L'z') ? (wchar_t)(*a - 32) : *a;
        wchar_t cb = (*b >= L'a' && *b <= L'z') ? (wchar_t)(*b - 32) : *b;
        if (ca != cb) return false;
        ++a; ++b;
    }
    return *a == *b;
}

static unsigned int win_attrs_to_sys(DWORD dw) {
    unsigned int a = 0u;
    if (dw & FILE_ATTRIBUTE_READONLY)      a |= PROVEN_SYS_FS_ATTR_READONLY;
    if (dw & FILE_ATTRIBUTE_HIDDEN)        a |= PROVEN_SYS_FS_ATTR_HIDDEN;
    if (dw & FILE_ATTRIBUTE_SYSTEM)        a |= PROVEN_SYS_FS_ATTR_SYSTEM;
    if (dw & FILE_ATTRIBUTE_ARCHIVE)       a |= PROVEN_SYS_FS_ATTR_ARCHIVE;
    if (dw & FILE_ATTRIBUTE_COMPRESSED)    a |= PROVEN_SYS_FS_ATTR_COMPRESSED;
    if (dw & FILE_ATTRIBUTE_ENCRYPTED)     a |= PROVEN_SYS_FS_ATTR_ENCRYPTED;
    if (dw & FILE_ATTRIBUTE_OFFLINE)       a |= PROVEN_SYS_FS_ATTR_OFFLINE;
    if (dw & FILE_ATTRIBUTE_REPARSE_POINT) a |= PROVEN_SYS_FS_ATTR_REPARSE;
    if (dw & FILE_ATTRIBUTE_SPARSE_FILE)   a |= PROVEN_SYS_FS_ATTR_SPARSE;
    return a;
}

/* A directory listing on Windows: a handle read in blocks of FILE_ID_BOTH_DIR_INFO, which carries each
 * entry's file id; the volume serial number is the directory's, read once. */
#define WIN_DIR_BUF 65536u
typedef struct {
    HANDLE h;
    unsigned long long dev;
    bool first, done, ids, reliable;
    const unsigned char *entry;   /* the next entry in buf, or NULL: read the next block */
    char *utf8_name;
    size_t utf8_cap;
    _Alignas(8) unsigned char buf[WIN_DIR_BUF];
} win_dir_t;

static proven_sys_dir_handle_t win_dir_from_handle(HANDLE h) {
    win_dir_t *wd = HeapAlloc(GetProcessHeap(), 0, sizeof *wd);
    if (!wd) { CloseHandle(h); return (proven_sys_dir_handle_t){ .internal = NULL }; }
    BY_HANDLE_FILE_INFORMATION info;
    wd->h = h;
    wd->dev = GetFileInformationByHandle(h, &info) ? (unsigned long long)info.dwVolumeSerialNumber : 0;
    DWORD fs_flags = 0;
    wchar_t fs_name[32] = {0};
    wd->reliable = GetVolumeInformationByHandleW(h, NULL, 0, NULL, NULL, &fs_flags, fs_name, 32) &&
                   (fs_flags & FILE_SUPPORTS_OPEN_BY_FILE_ID) != 0 &&
                   !pv_weq_ci(fs_name, L"FAT") &&
                   !pv_weq_ci(fs_name, L"FAT32") &&
                   !pv_weq_ci(fs_name, L"EXFAT");
    wd->first = true;
    wd->done = false;
    wd->ids = true;
    wd->entry = NULL;
    wd->utf8_name = NULL;
    wd->utf8_cap = 0;
    return (proven_sys_dir_handle_t){ .internal = wd };
}

proven_sys_dir_handle_t proven_sys_fs_dir_open(const char *path, proven_sys_fs_open_result_t *reason) {
    *reason = PROVEN_SYS_FS_OPEN_ERROR;
    /* By handle, not FindFirstFileW: the handle's listing carries each entry's file id (RFC-0070 Q5). */
    wchar_t *w = utf8_to_wide_alloc(path);
    if (!w) return (proven_sys_dir_handle_t){ .internal = NULL };
    HANDLE h = CreateFileW(w, FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS, NULL);
    const DWORD e = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;      /* before the free */
    HeapFree(GetProcessHeap(), 0, w);
    if (h == INVALID_HANDLE_VALUE) { *reason = open_reason(e); return (proven_sys_dir_handle_t){ .internal = NULL }; }
    FILE_ATTRIBUTE_TAG_INFO t;
    const bool known = GetFileInformationByHandleEx(h, FileAttributeTagInfo, &t, sizeof t) != 0;
    if (!known || !(t.FileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        CloseHandle(h);   /* backup semantics opens a file as well: a file is not a directory to list */
        if (known) *reason = PROVEN_SYS_FS_OPEN_NOT_DIR;
        return (proven_sys_dir_handle_t){ .internal = NULL };
    }
    const proven_sys_dir_handle_t d = win_dir_from_handle(h);
    if (d.internal) *reason = PROVEN_SYS_FS_OPEN_OK;
    return d;
}

proven_sys_dir_handle_t proven_sys_fs_dir_open_at(proven_sys_dir_handle_t parent, const char *name) {
    (void)parent; (void)name;
    return (proven_sys_dir_handle_t){ .internal = NULL };
}

bool proven_sys_fs_dir_supports_open_at(void) {
    return false;
}

bool proven_sys_fs_dir_ids(proven_sys_dir_handle_t handle, unsigned long long *dev, unsigned long long *ino) {
    (void)handle; (void)dev; (void)ino;
    return false;
}

void proven_sys_fs_dir_close(proven_sys_dir_handle_t handle) {
    if (!handle.internal) return;
    win_dir_t *wd = handle.internal;
    CloseHandle(wd->h);
    if (wd->utf8_name) HeapFree(GetProcessHeap(), 0, wd->utf8_name);
    HeapFree(GetProcessHeap(), 0, wd);
}

int proven_sys_fs_dir_step_ex(proven_sys_dir_handle_t handle, unsigned int flags, proven_sys_dir_entry_t *out_entry) {
    if (!handle.internal || !out_entry) return -1;
    (void)flags;
    win_dir_t *wd = handle.internal;
    for (;;) {
        if (!wd->entry) {
            if (wd->done) return 0;
            const FILE_INFO_BY_HANDLE_CLASS cls = wd->ids ? (wd->first ? FileIdBothDirectoryRestartInfo : FileIdBothDirectoryInfo)
                                                          : (wd->first ? FileFullDirectoryRestartInfo : FileFullDirectoryInfo);
            if (!GetFileInformationByHandleEx(wd->h, cls, wd->buf, WIN_DIR_BUF)) {
                const DWORD e = GetLastError();
                if (e == ERROR_NO_MORE_FILES) { wd->done = true; return 0; }
                /* A file system without the id class (some network ones): the same listing without ids. */
                if (wd->ids && wd->first && (e == ERROR_INVALID_PARAMETER || e == ERROR_NOT_SUPPORTED || e == ERROR_INVALID_LEVEL)) {
                    wd->ids = false;
                    continue;
                }
                return -1;
            }
            wd->first = false;
            wd->entry = wd->buf;
        }
        const unsigned char *e = wd->entry;
        ULONG next, attrs, name_bytes;
        LARGE_INTEGER eof, alloc_sz, mft, cft, aft, id = { 0 };
        const WCHAR *name;
        if (wd->ids) {
            const FILE_ID_BOTH_DIR_INFO *x = (const FILE_ID_BOTH_DIR_INFO *)e;
            next = x->NextEntryOffset; attrs = x->FileAttributes; eof = x->EndOfFile;
            alloc_sz = x->AllocationSize; mft = x->LastWriteTime; cft = x->CreationTime;
            aft = x->LastAccessTime; id = x->FileId;
            name = x->FileName; name_bytes = x->FileNameLength;
        } else {
            const FILE_FULL_DIR_INFO *x = (const FILE_FULL_DIR_INFO *)e;
            next = x->NextEntryOffset; attrs = x->FileAttributes; eof = x->EndOfFile;
            alloc_sz = x->AllocationSize; mft = x->LastWriteTime; cft = x->CreationTime;
            aft = x->LastAccessTime;
            name = x->FileName; name_bytes = x->FileNameLength;
        }
        wd->entry = next ? e + next : NULL;
        const int wlen = (int)(name_bytes / sizeof(WCHAR));   /* counted, not terminated */
        if ((wlen == 1 && name[0] == L'.') || (wlen == 2 && name[0] == L'.' && name[1] == L'.')) continue;

        *out_entry = (proven_sys_dir_entry_t){0};
        out_entry->is_symlink = (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        out_entry->is_dir = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
        out_entry->is_regular = !out_entry->is_dir && !out_entry->is_symlink;
        const uint64_t sz = out_entry->is_dir ? 0u : (uint64_t)eof.QuadPart;
        out_entry->file_size = sz;
        out_entry->size = sz > (uint64_t)PROVEN_SIZE_MAX ? PROVEN_SIZE_MAX : (size_t)sz;
        out_entry->dev = wd->dev;
        out_entry->ino = (unsigned long long)id.QuadPart;
        out_entry->file_id_hi = 0u;
        out_entry->obj_id_reliable = wd->ids && wd->reliable && out_entry->ino != 0u;
        pv_split(mft.QuadPart, &out_entry->mtime, &out_entry->mtime_ns);
        pv_split(cft.QuadPart, &out_entry->ctime, &out_entry->ctime_ns);
        pv_split(aft.QuadPart, &out_entry->atime, &out_entry->atime_ns);
        out_entry->has_times = true;
        out_entry->attrs = win_attrs_to_sys(attrs);
        out_entry->attrs_supported = PROVEN_SYS_FS_ATTR_ALL;
        out_entry->on_disk_bytes = out_entry->is_dir ? 0u : (alloc_sz.QuadPart > 0 ? (uint64_t)alloc_sz.QuadPart : 0u);
        out_entry->has_on_disk = !out_entry->is_dir;

        /* UTF-16 to UTF-8 with WC_ERR_INVALID_CHARS: NTFS allows a lone surrogate in a name, and without
         * the flag it became U+FFFD - a name that, opened, reaches a different file or none (RFC-0009
         * D-003). Such an entry is reported, not renamed. */
        const int need = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, name, wlen, NULL, 0, NULL, NULL);
        if (need <= 0) {
            if (GetLastError() == ERROR_NO_UNICODE_TRANSLATION) { out_entry->name = NULL; out_entry->name_len = 0; return 2; }
            return -1;
        }
        if (!wd->utf8_name || wd->utf8_cap < (size_t)need) {
            if (wd->utf8_name) HeapFree(GetProcessHeap(), 0, wd->utf8_name);
            wd->utf8_name = HeapAlloc(GetProcessHeap(), 0, (size_t)need);
            wd->utf8_cap = wd->utf8_name ? (size_t)need : 0;
            if (!wd->utf8_name) return -1;
        }
        if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, name, wlen, wd->utf8_name, need, NULL, NULL) != need) return -1;
        out_entry->name_len = (size_t)need;
        out_entry->name = wd->utf8_name;
        return 1;
    }
}

int proven_sys_fs_dir_step(proven_sys_dir_handle_t handle, proven_sys_dir_entry_t *out_entry) {
    return proven_sys_fs_dir_step_ex(handle, PROVEN_SYS_FS_DIR_OPT_FOLLOW | PROVEN_SYS_FS_DIR_OPT_SIZE, out_entry);
}

bool proven_sys_fs_dir_next(proven_sys_dir_handle_t handle, proven_sys_dir_entry_t *out_entry) {
    return proven_sys_fs_dir_step(handle, out_entry) == 1;
}

proven_sys_fs_open_result_t proven_sys_fs_chmod_checked(const char *path, unsigned int perms) {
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
}

bool proven_sys_fs_chmod(const char *path, unsigned int perms) {
    return proven_sys_fs_chmod_checked(path, perms) == PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_fchmod_checked(proven_sys_file_handle_t handle, unsigned int perms) {
    if (!handle.handle) return PROVEN_SYS_FS_OPEN_ERROR;
    HANDLE h = (HANDLE)handle.handle;
    FILE_BASIC_INFO info;
    if (!GetFileInformationByHandleEx(h, FileBasicInfo, &info, sizeof info)) return open_reason(GetLastError());

    /* Same mapping as the pathname form: the owner-write bit is the only one Windows
     * has anywhere to put. This is not an ACL and does not pretend to be one. */
    if (!(perms & 0200u)) info.FileAttributes |= FILE_ATTRIBUTE_READONLY;
    else info.FileAttributes &= (DWORD)~((DWORD)FILE_ATTRIBUTE_READONLY);
    if (info.FileAttributes == 0) info.FileAttributes = FILE_ATTRIBUTE_NORMAL;

    if (!SetFileInformationByHandle(h, FileBasicInfo, &info, sizeof info)) return path_refusal(GetLastError());
    return PROVEN_SYS_FS_OPEN_OK;
}

bool proven_sys_fs_fchmod(proven_sys_file_handle_t handle, unsigned int perms) {
    return proven_sys_fs_fchmod_checked(handle, perms) == PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_lock_checked(proven_sys_file_handle_t handle, int type, bool wait) {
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
}

bool proven_sys_fs_lock(proven_sys_file_handle_t handle, int type, bool wait) {
    return proven_sys_fs_lock_checked(handle, type, wait) == PROVEN_SYS_FS_OPEN_OK;
}

static bool pv_fill_stat(HANDLE h, proven_sys_fs_stat_t *out);   /* with the calls under a handle, below */

proven_sys_fs_stat_result_t proven_sys_fs_stat_checked(const char *path, proven_sys_fs_stat_t *out_stat) {
    if (!path || !out_stat) return PROVEN_SYS_FS_STAT_ERROR;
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

    /* One record for every stat form (RFC-0070): pv_fill_stat, with the access and change times and
     * the link count. Opened following a link, so is_link is false here. */
    const bool filled = pv_fill_stat(h, out_stat);
    CloseHandle(h);
    if (!filled) return PROVEN_SYS_FS_STAT_ERROR;
    out_stat->is_link = false;
    return PROVEN_SYS_FS_STAT_OK;
}

bool proven_sys_fs_stat(const char *path, proven_sys_fs_stat_t *out_stat) {
    return proven_sys_fs_stat_checked(path, out_stat) == PROVEN_SYS_FS_STAT_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_link_checked(const char *oldpath, const char *newpath) {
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
}

bool proven_sys_fs_link(const char *oldpath, const char *newpath) {
    return proven_sys_fs_link_checked(oldpath, newpath) == PROVEN_SYS_FS_OPEN_OK;
}

static proven_sys_fs_open_result_t win_link_refusal(DWORD e) {
    switch (e) {
        case ERROR_PRIVILEGE_NOT_HELD: case ERROR_ACCESS_DENIED: return PROVEN_SYS_FS_OPEN_DENIED;
        case ERROR_PATH_NOT_FOUND:                               return PROVEN_SYS_FS_OPEN_NOT_FOUND;
        case ERROR_ALREADY_EXISTS: case ERROR_FILE_EXISTS:       return PROVEN_SYS_FS_OPEN_EXISTS;
        case ERROR_INVALID_FUNCTION: case ERROR_NOT_SUPPORTED:   return PROVEN_SYS_FS_OPEN_UNSUPPORTED;   /* FAT, exFAT */
        default:                                                 return PROVEN_SYS_FS_OPEN_ERROR;
    }
}

/* A symbolic link to a file (kind 0) or a directory (1); -1 asks what the target is. */
static proven_sys_fs_open_result_t win_symlink(const char *target, const char *linkpath, int kind) {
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
    if (kind < 0) {
        wchar_t *probe = utf8_to_wide_alloc(probe8);
        DWORD attrs = probe ? GetFileAttributesW(probe) : INVALID_FILE_ATTRIBUTES;
        if (probe) HeapFree(GetProcessHeap(), 0, probe);
        kind = attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY);
    }
    DWORD flags = kind ? SYMBOLIC_LINK_FLAG_DIRECTORY : 0;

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
    return win_link_refusal(e);
}

proven_sys_fs_open_result_t proven_sys_fs_symlink_checked(const char *target, const char *linkpath) {
    return win_symlink(target, linkpath, -1);
}

bool proven_sys_fs_symlink(const char *target, const char *linkpath) {
    return proven_sys_fs_symlink_checked(target, linkpath) == PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_mmap_res_t proven_sys_fs_create(proven_sys_file_handle_t handle, size_t offset, size_t size, int prot, int flags) {
    proven_sys_mmap_res_t res = { .ptr = NULL, .internal_handle = NULL };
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
}

size_t proven_sys_fs_mmap_offset_granularity(void) {
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    return (size_t)info.dwAllocationGranularity;
}

bool proven_sys_fs_destroy(void *ptr, size_t size, void *internal_handle) {
    (void)size;
    UnmapViewOfFile(ptr);
    if (internal_handle) CloseHandle((HANDLE)internal_handle);
    return true;
}

bool proven_sys_fs_sync(void *ptr, size_t size) {
    return FlushViewOfFile(ptr, size) != 0;
}

/* ===========================================================================================
 * A directory handle and calls under it (RFC-0070 P1). POSIX: the *at calls with O_NOFOLLOW; a
 * refusal is then classified by looking at the name without following it, because the errno a
 * system gives for "a link was there" differs (ELOOP, EMLINK, ENOTDIR with O_DIRECTORY).
 * =========================================================================================== */

/*
 * Windows. The calls under a handle are ntdll's NtCreateFile (RootDirectory: the handle; the name: one
 * component) and NtSetInformationFile, found at run time - ntdll is mapped into every process, and a
 * program linking this library then links nothing new. Every open says FILE_OPEN_REPARSE_POINT, so a
 * reparse point (a symlink, a junction, any other) is opened as itself and refused when it is one.
 *
 * Measured on Windows 11, x86-64 and i686 (RFC-0070 probe, 2026-12-10): a file opened this way works with
 * ReadFile, WriteFile and the positioned reads; FILE_OVERWRITE_IF with FILE_OPEN_REPARSE_POINT turns a
 * symlink into an empty regular file - so a truncating open opens without truncating, checks that the
 * name is no link, and truncates through the handle; FILE_CREATE over a link is a name collision; the
 * Ex rename and disposition classes work with a RootDirectory; an empty name relative to a directory is
 * a fresh handle on it (ReOpenFile refuses a directory); `nul` and `a.` are made as names under a root.
 */
typedef NTSTATUS (NTAPI *pv_NtCreateFile_t)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PIO_STATUS_BLOCK, PLARGE_INTEGER,
                                            ULONG, ULONG, ULONG, ULONG, PVOID, ULONG);
typedef NTSTATUS (NTAPI *pv_NtSetInformationFile_t)(HANDLE, PIO_STATUS_BLOCK, PVOID, ULONG, ULONG);
typedef ULONG (NTAPI *pv_RtlNtStatusToDosError_t)(NTSTATUS);
static pv_NtCreateFile_t pv_NtCreateFile;
static pv_NtSetInformationFile_t pv_NtSetInformationFile;
static pv_RtlNtStatusToDosError_t pv_RtlNtStatusToDosError;
static INIT_ONCE pv_nt_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK pv_nt_load(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    if (!nt) return TRUE;
    pv_NtCreateFile = (pv_NtCreateFile_t)(void *)GetProcAddress(nt, "NtCreateFile");
    pv_NtSetInformationFile = (pv_NtSetInformationFile_t)(void *)GetProcAddress(nt, "NtSetInformationFile");
    pv_RtlNtStatusToDosError = (pv_RtlNtStatusToDosError_t)(void *)GetProcAddress(nt, "RtlNtStatusToDosError");
    return TRUE;
}
static bool pv_nt(void) {
    (void)InitOnceExecuteOnce(&pv_nt_once, pv_nt_load, NULL, NULL);
    return pv_NtCreateFile && pv_NtSetInformationFile && pv_RtlNtStatusToDosError;
}

#define PV_ST_COLLISION        ((NTSTATUS)0xC0000035L)
#define PV_ST_NAME_NOT_FOUND   ((NTSTATUS)0xC0000034L)
#define PV_ST_PATH_NOT_FOUND   ((NTSTATUS)0xC000003AL)
#define PV_ST_IS_A_DIRECTORY   ((NTSTATUS)0xC00000BAL)
#define PV_ST_NOT_A_DIRECTORY  ((NTSTATUS)0xC0000103L)
#define PV_ST_DISK_FULL        ((NTSTATUS)0xC000007FL)
#define PV_ST_INVALID_PARAM    ((NTSTATUS)0xC000000DL)
#define PV_ST_NOT_SUPPORTED    ((NTSTATUS)0xC00000BBL)
#define PV_ST_INVALID_CLASS    ((NTSTATUS)0xC0000003L)
#define PV_FILE_OPEN           1u
#define PV_FILE_CREATE         2u
#define PV_FILE_OPEN_IF        3u
#define PV_DIRECTORY_FILE      0x00000001u
#define PV_SYNC_NONALERT       0x00000020u
#define PV_NON_DIRECTORY_FILE  0x00000040u
#define PV_OPEN_REPARSE_POINT  0x00200000u

static proven_sys_fs_open_result_t pv_reason(NTSTATUS st) {
    if (st == PV_ST_COLLISION) return PROVEN_SYS_FS_OPEN_EXISTS;
    if (st == PV_ST_NAME_NOT_FOUND || st == PV_ST_PATH_NOT_FOUND) return PROVEN_SYS_FS_OPEN_NOT_FOUND;
    if (st == PV_ST_IS_A_DIRECTORY) return PROVEN_SYS_FS_OPEN_IS_DIR;
    if (st == PV_ST_NOT_A_DIRECTORY) return PROVEN_SYS_FS_OPEN_NOT_DIR;
    if (st == PV_ST_DISK_FULL) return PROVEN_SYS_FS_OPEN_NO_SPACE;
    const DWORD e = pv_RtlNtStatusToDosError(st);
    SetLastError(e);
    return path_refusal(e);   /* ACCESS_DENIED (a read-only file deleted), SHARING, DIR_NOT_EMPTY, NOT_SAME_DEVICE */
}

/* The name (checked by fs.c: one component, at most 1,023 bytes of UTF-8) as UTF-16 on the stack. */
typedef struct { wchar_t w[1024]; USHORT bytes; } pv_name_t;
static bool pv_name(const char *name, pv_name_t *out) {
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name, -1, out->w, 1024);
    if (n <= 0) return false;
    out->bytes = (USHORT)((n - 1) * (int)sizeof(wchar_t));
    return true;
}

/* NtCreateFile relative to `root`: share everything (as proven_fs_open), synchronous, a reparse point as
 * itself, the name compared without case as Win32 does. */
static HANDLE pv_open_sd(HANDLE root, const wchar_t *name, USHORT bytes, ACCESS_MASK access, ULONG disposition,
                         ULONG options, SECURITY_DESCRIPTOR *sd, NTSTATUS *status) {
    UNICODE_STRING us;
    us.Buffer = (PWSTR)name;
    us.Length = bytes;
    us.MaximumLength = bytes;
    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa, &us, OBJ_CASE_INSENSITIVE, root, sd);
    IO_STATUS_BLOCK io;
    HANDLE h = NULL;
    *status = pv_NtCreateFile(&h, access | SYNCHRONIZE, &oa, &io, NULL, FILE_ATTRIBUTE_NORMAL,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, disposition,
                              options | PV_SYNC_NONALERT | PV_OPEN_REPARSE_POINT, NULL, 0);
    return *status >= 0 ? h : NULL;
}
static HANDLE pv_open(HANDLE root, const wchar_t *name, USHORT bytes, ACCESS_MASK access, ULONG disposition,
                      ULONG options, NTSTATUS *status) {
    return pv_open_sd(root, name, bytes, access, disposition, options, NULL, status);
}

static DWORD pv_attrs(HANDLE h) {
    FILE_ATTRIBUTE_TAG_INFO t;
    return GetFileInformationByHandleEx(h, FileAttributeTagInfo, &t, sizeof t) ? t.FileAttributes : INVALID_FILE_ATTRIBUTES;
}

/* What `name` of `dir` is, not following it: 'l' a link, 'd' a directory, 'o' anything else, 0 nothing. */
static char pv_kind_at(HANDLE dir, const pv_name_t *n) {
    NTSTATUS st;
    HANDLE h = pv_open(dir, n->w, n->bytes, FILE_READ_ATTRIBUTES, PV_FILE_OPEN, 0, &st);
    if (!h) return 0;
    const DWORD a = pv_attrs(h);
    CloseHandle(h);
    if (a == INVALID_FILE_ATTRIBUTES) return 0;
    return (a & FILE_ATTRIBUTE_REPARSE_POINT) ? 'l' : (a & FILE_ATTRIBUTE_DIRECTORY) ? 'd' : 'o';
}

/* FILE_RENAME_INFORMATION(_EX): a ULONG of flags (the older class: a BOOLEAN in its first byte), the
 * target's directory, the name. */
typedef struct { ULONG flags; HANDLE root; ULONG bytes; WCHAR name[1024]; } pv_rename_t;

/* FILETIME helpers pv_split (defined above) and pv_join. */
static bool pv_join(long long sec, unsigned int ns, LARGE_INTEGER *out) {
    if (sec < -11644473600LL || sec > 910692730085LL) return false;   /* 1601 .. 30828 */
    out->QuadPart = (sec + 11644473600LL) * 10000000LL + (long long)(ns / 100u);
    return true;
}

/* An open handle's record: the path form, the _at form and the handle forms all answer through here. */
static bool pv_fill_stat(HANDLE h, proven_sys_fs_stat_t *out) {
    BY_HANDLE_FILE_INFORMATION info;
    FILE_BASIC_INFO basic;
    if (!GetFileInformationByHandle(h, &info) || !GetFileInformationByHandleEx(h, FileBasicInfo, &basic, sizeof basic)) return false;
    out->is_link = (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    out->is_dir = (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    out->is_regular = !out->is_dir && !out->is_link;
    /* A reparse point that is no link (dedup, a cloud placeholder) keeps its size, as before RFC-0070:
     * only a directory reads as 0. */
    if (out->is_dir) {
        out->size = 0;
    } else {
        const uint64_t sz = ((uint64_t)info.nFileSizeHigh << 32) | info.nFileSizeLow;
        if (sz > (uint64_t)PROVEN_SIZE_MAX) return false;
        out->size = (size_t)sz;
    }
    out->mode = out->is_dir ? 0755u : 0644u;
    if (info.dwFileAttributes & FILE_ATTRIBUTE_READONLY) out->mode &= (unsigned int)~0222u;
    pv_split(basic.LastWriteTime.QuadPart, &out->mtime, &out->mtime_ns);
    pv_split(basic.LastAccessTime.QuadPart, &out->atime, &out->atime_ns);
    pv_split(basic.ChangeTime.QuadPart, &out->ctime, &out->ctime_ns);
    out->dev = (unsigned long long)info.dwVolumeSerialNumber;
    out->ino = ((unsigned long long)info.nFileIndexHigh << 32) | (unsigned long long)info.nFileIndexLow;
    out->uid = 0;
    out->gid = 0;
    out->nlink = (unsigned long long)info.nNumberOfLinks;
    out->attrs_supported = PROVEN_SYS_FS_ATTR_ALL;
    out->attrs = win_attrs_to_sys(info.dwFileAttributes);
    return true;
}

bool proven_sys_fs_dirh_valid(proven_sys_dirh_t dir) { return dir.handle != NULL; }

proven_sys_dirh_t proven_sys_fs_dirh_open(const char *path, proven_sys_fs_open_result_t *reason) {
    wchar_t *w = utf8_to_wide_alloc(path);
    if (!w) { *reason = PROVEN_SYS_FS_OPEN_ERROR; return (proven_sys_dirh_t){ 0 }; }
    HANDLE h = CreateFileW(w, FILE_LIST_DIRECTORY | FILE_TRAVERSE | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS, NULL);
    const DWORD e = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    HeapFree(GetProcessHeap(), 0, w);
    if (h == INVALID_HANDLE_VALUE) { *reason = open_reason(e); return (proven_sys_dirh_t){ 0 }; }
    const DWORD a = pv_attrs(h);
    if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) {   /* backup semantics opens a file too */
        CloseHandle(h);
        *reason = a == INVALID_FILE_ATTRIBUTES ? PROVEN_SYS_FS_OPEN_ERROR : PROVEN_SYS_FS_OPEN_NOT_DIR;
        return (proven_sys_dirh_t){ 0 };
    }
    *reason = PROVEN_SYS_FS_OPEN_OK;
    return (proven_sys_dirh_t){ .handle = h };
}

#define PV_FSCTL_GET_REPARSE_POINT_CMD 0x000900A8u
#define PV_REPARSE_TAG_SYMLINK         0xA000000Cu
#define PV_REPARSE_TAG_MOUNT_POINT     0xA0000003u

static uint16_t pv_rd_u16(const unsigned char *p) {
    return (uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8);
}

static uint32_t pv_rd_u32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool pv_is_name_surrogate_reparse(HANDLE h) {
    _Alignas(8) unsigned char rbuf[16384];
    DWORD bytes_ret = 0;
    if (!DeviceIoControl(h, PV_FSCTL_GET_REPARSE_POINT_CMD, NULL, 0, rbuf, (DWORD)sizeof rbuf, &bytes_ret, NULL) ||
        bytes_ret < 4u) {
        return true;   /* fail closed: treat unreadable reparse point as a link */
    }
    const uint32_t tag = pv_rd_u32(rbuf);
    return (tag & 0x20000000u) != 0u;   /* IsReparseTagNameSurrogate bit */
}

proven_sys_dirh_t proven_sys_fs_dirh_open_at_ex(proven_sys_dirh_t dir, const char *name, bool follow_symlinks,
                                                bool allow_non_link_reparse, proven_sys_fs_open_result_t *reason) {
    pv_name_t n;
    if (!pv_nt() || !pv_name(name, &n)) { *reason = PROVEN_SYS_FS_OPEN_ERROR; return (proven_sys_dirh_t){ 0 }; }
    NTSTATUS st;
    HANDLE h = pv_open((HANDLE)dir.handle, n.w, n.bytes, FILE_LIST_DIRECTORY | FILE_TRAVERSE | FILE_READ_ATTRIBUTES,
                       PV_FILE_OPEN, PV_DIRECTORY_FILE, &st);
    if (!h) {
        if (follow_symlinks && pv_kind_at((HANDLE)dir.handle, &n) == 'l') {
            char dirbuf[4096];
            bool unsup = false;
            size_t dlen = proven_sys_fs_dirh_final_name(dir, dirbuf, sizeof dirbuf - 1, &unsup);
            if (dlen > 0 && dlen < sizeof dirbuf && strlen(name) + dlen + 2 < sizeof dirbuf) {
                dirbuf[dlen] = '\\';
                memcpy(dirbuf + dlen + 1, name, strlen(name) + 1);
                return proven_sys_fs_dirh_open(dirbuf, reason);
            }
        }
        *reason = (!follow_symlinks && pv_kind_at((HANDLE)dir.handle, &n) == 'l')
            ? PROVEN_SYS_FS_OPEN_IS_LINK : pv_reason(st);
        return (proven_sys_dirh_t){ 0 };
    }
    const DWORD a = pv_attrs(h);
    if (a == INVALID_FILE_ATTRIBUTES) {
        CloseHandle(h);
        *reason = PROVEN_SYS_FS_OPEN_ERROR;
        return (proven_sys_dirh_t){ 0 };
    }
    if ((a & FILE_ATTRIBUTE_REPARSE_POINT) != 0 && follow_symlinks && pv_is_name_surrogate_reparse(h)) {
        /* The handle is the link itself, and no name under it is found: open where it leads, by path. */
        CloseHandle(h);
        char dirbuf[4096];
        bool unsup = false;
        const size_t dlen = proven_sys_fs_dirh_final_name(dir, dirbuf, sizeof dirbuf - 1, &unsup);
        if (dlen == 0 || dlen >= sizeof dirbuf || strlen(name) + dlen + 2 >= sizeof dirbuf) {
            *reason = PROVEN_SYS_FS_OPEN_ERROR;
            return (proven_sys_dirh_t){ 0 };
        }
        dirbuf[dlen] = '\\';
        memcpy(dirbuf + dlen + 1, name, strlen(name) + 1);
        return proven_sys_fs_dirh_open(dirbuf, reason);
    }
    if ((a & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        const bool reject_link = !follow_symlinks &&
            (!allow_non_link_reparse || pv_is_name_surrogate_reparse(h));
        if (reject_link) {
            CloseHandle(h);
            *reason = PROVEN_SYS_FS_OPEN_IS_LINK;
            return (proven_sys_dirh_t){ 0 };
        }
    }
    *reason = PROVEN_SYS_FS_OPEN_OK;
    return (proven_sys_dirh_t){ .handle = h };
}

proven_sys_dirh_t proven_sys_fs_dirh_open_at(proven_sys_dirh_t dir, const char *name, proven_sys_fs_open_result_t *reason) {
    return proven_sys_fs_dirh_open_at_ex(dir, name, false, false, reason);
}

void proven_sys_fs_dirh_close(proven_sys_dirh_t dir) {
    if (dir.handle) CloseHandle((HANDLE)dir.handle);
}

proven_sys_file_handle_t proven_sys_fs_open_at_ex(proven_sys_dirh_t dir, const char *name, int flags,
                                                   bool follow_symlinks, bool allow_non_link_reparse,
                                                   proven_sys_fs_open_result_t *reason) {
    pv_name_t n;
    if (!pv_nt() || !pv_name(name, &n)) { *reason = PROVEN_SYS_FS_OPEN_ERROR; return (proven_sys_file_handle_t){ 0 }; }
    ACCESS_MASK access = FILE_READ_ATTRIBUTES;
    if (flags & PROVEN_SYS_FS_READ) access |= GENERIC_READ;
    if (flags & PROVEN_SYS_FS_APPEND) access |= FILE_APPEND_DATA;
    else if (flags & (PROVEN_SYS_FS_WRITE | PROVEN_SYS_FS_TRUNC)) access |= GENERIC_WRITE;
    const ULONG disposition = (flags & PROVEN_SYS_FS_CREATE_NEW) ? PV_FILE_CREATE
                            : (flags & PROVEN_SYS_FS_CREATE) ? PV_FILE_OPEN_IF : PV_FILE_OPEN;
    pv_owner_only_t oo;
    SECURITY_DESCRIPTOR *sd = NULL;
    if ((flags & PROVEN_SYS_FS_OWNER_ONLY) && !(sd = pv_owner_only_sd(&oo, false))) {
        *reason = PROVEN_SYS_FS_OPEN_ERROR;
        return (proven_sys_file_handle_t){ 0 };
    }
    NTSTATUS st;
    HANDLE h = pv_open_sd((HANDLE)dir.handle, n.w, n.bytes, access, disposition, PV_NON_DIRECTORY_FILE, sd, &st);
    if (!h) {
        const char k = pv_kind_at((HANDLE)dir.handle, &n);
        *reason = (!follow_symlinks && k == 'l') ? PROVEN_SYS_FS_OPEN_IS_LINK
                : k == 'd' ? PROVEN_SYS_FS_OPEN_IS_DIR : pv_reason(st);
        return (proven_sys_file_handle_t){ 0 };
    }
    const DWORD a = pv_attrs(h);
    if (a == INVALID_FILE_ATTRIBUTES) {
        CloseHandle(h);
        *reason = PROVEN_SYS_FS_OPEN_ERROR;
        return (proven_sys_file_handle_t){ 0 };
    }
    if ((a & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        const bool is_surr = pv_is_name_surrogate_reparse(h);
        if (follow_symlinks) {
            /* Allowed symlink: re-open via resolved directory path without FILE_OPEN_REPARSE_POINT */
            char dirbuf[4096];
            bool unsup = false;
            size_t dlen = proven_sys_fs_dirh_final_name(dir, dirbuf, sizeof dirbuf - 1, &unsup);
            CloseHandle(h);
            if (dlen > 0 && dlen < sizeof dirbuf && strlen(name) + dlen + 2 < sizeof dirbuf) {
                dirbuf[dlen] = '\\';
                memcpy(dirbuf + dlen + 1, name, strlen(name) + 1);
                return proven_sys_fs_open_checked(dirbuf, flags, reason);
            }
            *reason = PROVEN_SYS_FS_OPEN_ERROR;
            return (proven_sys_file_handle_t){ 0 };
        }
        if (!allow_non_link_reparse || is_surr) {
            CloseHandle(h);
            *reason = PROVEN_SYS_FS_OPEN_IS_LINK;
            return (proven_sys_file_handle_t){ 0 };
        }
    }
    if (flags & PROVEN_SYS_FS_TRUNC) {
        FILE_END_OF_FILE_INFO eof;
        eof.EndOfFile.QuadPart = 0;
        if (!SetFileInformationByHandle(h, FileEndOfFileInfo, &eof, sizeof eof)) {
            const DWORD e = GetLastError();
            CloseHandle(h);
            *reason = open_reason(e);
            return (proven_sys_file_handle_t){ 0 };
        }
    }
    *reason = PROVEN_SYS_FS_OPEN_OK;
    return (proven_sys_file_handle_t){ .handle = h };
}

proven_sys_file_handle_t proven_sys_fs_open_at(proven_sys_dirh_t dir, const char *name, int flags,
                                               proven_sys_fs_open_result_t *reason) {
    return proven_sys_fs_open_at_ex(dir, name, flags, false, false, reason);
}

proven_sys_fs_open_result_t proven_sys_fs_mkdir_at(proven_sys_dirh_t dir, const char *name, bool owner_only) {
    pv_name_t n;
    if (!pv_nt() || !pv_name(name, &n)) return PROVEN_SYS_FS_OPEN_ERROR;
    pv_owner_only_t oo;
    SECURITY_DESCRIPTOR *sd = NULL;
    if (owner_only && !(sd = pv_owner_only_sd(&oo, true))) return PROVEN_SYS_FS_OPEN_ERROR;
    NTSTATUS st;
    HANDLE h = pv_open_sd((HANDLE)dir.handle, n.w, n.bytes, FILE_LIST_DIRECTORY, PV_FILE_CREATE, PV_DIRECTORY_FILE, sd, &st);
    if (h) { CloseHandle(h); return PROVEN_SYS_FS_OPEN_OK; }
    if (pv_kind_at((HANDLE)dir.handle, &n) == 'l') return PROVEN_SYS_FS_OPEN_IS_LINK;
    /* A name taken by a file answers "not a directory" with FILE_CREATE: it is taken all the same. */
    return st == PV_ST_IS_A_DIRECTORY || st == PV_ST_NOT_A_DIRECTORY ? PROVEN_SYS_FS_OPEN_EXISTS : pv_reason(st);
}

proven_sys_fs_open_result_t proven_sys_fs_remove_at(proven_sys_dirh_t dir, const char *name, bool is_dir) {
    pv_name_t n;
    if (!pv_nt() || !pv_name(name, &n)) return PROVEN_SYS_FS_OPEN_ERROR;
    NTSTATUS st;
    HANDLE h = pv_open((HANDLE)dir.handle, n.w, n.bytes, DELETE | FILE_READ_ATTRIBUTES, PV_FILE_OPEN, 0, &st);
    if (!h) return pv_reason(st);
    const DWORD a = pv_attrs(h);
    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_OK;
    if (a == INVALID_FILE_ATTRIBUTES) why = PROVEN_SYS_FS_OPEN_ERROR;
    else if (a & FILE_ATTRIBUTE_REPARSE_POINT) { if (is_dir) why = PROVEN_SYS_FS_OPEN_NOT_DIR; }   /* a link goes as a file */
    else if ((a & FILE_ATTRIBUTE_DIRECTORY) && !is_dir) why = PROVEN_SYS_FS_OPEN_IS_DIR;
    else if (!(a & FILE_ATTRIBUTE_DIRECTORY) && is_dir) why = PROVEN_SYS_FS_OPEN_NOT_DIR;
    if (why == PROVEN_SYS_FS_OPEN_OK) {
        IO_STATUS_BLOCK io;
        ULONG ex = 0x1u | 0x2u;   /* FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS */
        st = pv_NtSetInformationFile(h, &io, &ex, sizeof ex, 64 /* FileDispositionInformationEx */);
        if (st == PV_ST_INVALID_PARAM || st == PV_ST_NOT_SUPPORTED || st == PV_ST_INVALID_CLASS) {
            BOOLEAN del = TRUE;   /* older Windows, FAT: the name goes at the last close */
            st = pv_NtSetInformationFile(h, &io, &del, sizeof del, 13 /* FileDispositionInformation */);
        }
        if (st < 0) why = pv_reason(st);
    }
    CloseHandle(h);
    return why;
}

proven_sys_fs_open_result_t proven_sys_fs_rename_at(proven_sys_dirh_t from, const char *from_name,
                                                    proven_sys_dirh_t to, const char *to_name, bool replace) {
    pv_name_t f, t;
    if (!pv_nt() || !pv_name(from_name, &f) || !pv_name(to_name, &t)) return PROVEN_SYS_FS_OPEN_ERROR;
    NTSTATUS st;
    HANDLE h = pv_open((HANDLE)from.handle, f.w, f.bytes, DELETE | FILE_READ_ATTRIBUTES, PV_FILE_OPEN, 0, &st);
    if (!h) return pv_reason(st);
    pv_rename_t r;
    memset(&r, 0, sizeof r);
    r.flags = 0x2u | (replace ? 0x1u : 0u);   /* POSIX_SEMANTICS | REPLACE_IF_EXISTS */
    r.root = (HANDLE)to.handle;
    r.bytes = t.bytes;
    memcpy(r.name, t.w, t.bytes);
    /* The whole buffer, not offsetof(name) + bytes: the system wants at least the declared structure
     * (FileName[1], padded), so a one-character name sized exactly is STATUS_INFO_LENGTH_MISMATCH -
     * measured: "h" failed where "h2" did not. FileNameLength says how much of it is the name. */
    const ULONG size = (ULONG)sizeof r;
    IO_STATUS_BLOCK io;
    st = pv_NtSetInformationFile(h, &io, &r, size, 65 /* FileRenameInformationEx */);
    if (st == PV_ST_INVALID_PARAM || st == PV_ST_NOT_SUPPORTED || st == PV_ST_INVALID_CLASS) {
        r.flags = replace ? 1u : 0u;   /* the older class: ReplaceIfExists in the first byte */
        st = pv_NtSetInformationFile(h, &io, &r, size, 10 /* FileRenameInformation */);
    }
    CloseHandle(h);
    if (st >= 0) return PROVEN_SYS_FS_OPEN_OK;
    if (st == PV_ST_COLLISION) return replace ? PROVEN_SYS_FS_OPEN_DENIED : PROVEN_SYS_FS_OPEN_EXISTS;
    return pv_reason(st);
}

proven_sys_fs_stat_result_t proven_sys_fs_stat_at(proven_sys_dirh_t dir, const char *name, proven_sys_fs_stat_t *out) {
    pv_name_t n;
    if (!pv_nt() || !pv_name(name, &n)) return PROVEN_SYS_FS_STAT_ERROR;
    NTSTATUS st;
    HANDLE h = pv_open((HANDLE)dir.handle, n.w, n.bytes, FILE_READ_ATTRIBUTES, PV_FILE_OPEN, 0, &st);
    if (!h) return (st == PV_ST_NAME_NOT_FOUND || st == PV_ST_PATH_NOT_FOUND) ? PROVEN_SYS_FS_STAT_NOT_FOUND : PROVEN_SYS_FS_STAT_ERROR;
    const bool ok = pv_fill_stat(h, out);
    CloseHandle(h);
    return ok ? PROVEN_SYS_FS_STAT_OK : PROVEN_SYS_FS_STAT_ERROR;
}

bool proven_sys_fs_fstat(proven_sys_file_handle_t file, proven_sys_fs_stat_t *out) {
    return file.handle && pv_fill_stat((HANDLE)file.handle, out);
}

bool proven_sys_fs_dirh_stat(proven_sys_dirh_t dir, proven_sys_fs_stat_t *out) {
    return dir.handle && pv_fill_stat((HANDLE)dir.handle, out);
}

/* Zero in a FILE_BASIC_INFO time means "leave it". */
static bool pv_times(FILE_BASIC_INFO *b, long long as, unsigned int ans, long long ms, unsigned int mns) {
    memset(b, 0, sizeof *b);
    if (ans != PROVEN_SYS_FS_TIME_KEEP && !pv_join(as, ans, &b->LastAccessTime)) return false;
    if (mns != PROVEN_SYS_FS_TIME_KEEP && !pv_join(ms, mns, &b->LastWriteTime)) return false;
    return true;
}

proven_sys_fs_open_result_t proven_sys_fs_set_times(proven_sys_file_handle_t file, long long atime, unsigned int atime_ns,
                                                    long long mtime, unsigned int mtime_ns) {
    FILE_BASIC_INFO b;
    if (!pv_times(&b, atime, atime_ns, mtime, mtime_ns)) return PROVEN_SYS_FS_OPEN_ERROR;
    if (SetFileInformationByHandle((HANDLE)file.handle, FileBasicInfo, &b, sizeof b)) return PROVEN_SYS_FS_OPEN_OK;
    DWORD e = GetLastError();
    if (e == ERROR_ACCESS_DENIED) {
        /* A file opened only to read may not write its attributes through that handle; POSIX lets its
         * owner set the times anyway. Ask for that one right on a handle of its own. */
        HANDLE w = ReOpenFile((HANDLE)file.handle, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0);
        if (w != INVALID_HANDLE_VALUE) {
            const BOOL ok = SetFileInformationByHandle(w, FileBasicInfo, &b, sizeof b);
            e = ok ? 0 : GetLastError();
            CloseHandle(w);
            if (ok) return PROVEN_SYS_FS_OPEN_OK;
        }
    }
    return path_refusal(e);
}

proven_sys_fs_open_result_t proven_sys_fs_set_times_at(proven_sys_dirh_t dir, const char *name, long long atime,
                                                       unsigned int atime_ns, long long mtime, unsigned int mtime_ns) {
    pv_name_t n;
    FILE_BASIC_INFO b;
    if (!pv_nt() || !pv_name(name, &n) || !pv_times(&b, atime, atime_ns, mtime, mtime_ns)) return PROVEN_SYS_FS_OPEN_ERROR;
    NTSTATUS st;
    HANDLE h = pv_open((HANDLE)dir.handle, n.w, n.bytes, FILE_WRITE_ATTRIBUTES | FILE_READ_ATTRIBUTES, PV_FILE_OPEN, 0, &st);
    if (!h) return pv_reason(st);
    const BOOL ok = SetFileInformationByHandle(h, FileBasicInfo, &b, sizeof b);
    const DWORD e = ok ? 0 : GetLastError();
    CloseHandle(h);
    return ok ? PROVEN_SYS_FS_OPEN_OK : path_refusal(e);
}

proven_sys_dir_handle_t proven_sys_fs_dir_open_dirh(proven_sys_dirh_t dir) {
    if (!pv_nt()) return (proven_sys_dir_handle_t){ .internal = NULL };
    NTSTATUS st;
    /* The empty name relative to the directory: a handle of its own, so this listing has its own place. */
    HANDLE h = pv_open((HANDLE)dir.handle, L"", 0, FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES | FILE_TRAVERSE,
                       PV_FILE_OPEN, PV_DIRECTORY_FILE, &st);
    if (!h) return (proven_sys_dir_handle_t){ .internal = NULL };
    return win_dir_from_handle(h);
}

static size_t pv_final_name_handle(HANDLE h, char *out, size_t cap, bool *unsupported) {
    *unsupported = false;
    if (!h) return 0;
    const DWORD need = GetFinalPathNameByHandleW(h, NULL, 0, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (need == 0) return 0;
    wchar_t *w = HeapAlloc(GetProcessHeap(), 0, ((size_t)need + 1) * sizeof(wchar_t));
    if (!w) return 0;
    const DWORD got = GetFinalPathNameByHandleW(h, w, need + 1, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    size_t result = 0;
    if (got > 0 && got <= need) {
        /* \\?\C:\x -> C:\x; \\?\UNC\server\share -> \\server\share */
        const wchar_t *v = w;
        int len = (int)got;
        if (len >= 8 && wcsncmp(w, L"\\\\?\\UNC\\", 8) == 0) { w[6] = L'\\'; v = w + 6; len -= 6; }
        else if (len >= 4 && wcsncmp(w, L"\\\\?\\", 4) == 0) { v = w + 4; len -= 4; }
        const int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, v, len, NULL, 0, NULL, NULL);
        if (n > 0) {
            result = (size_t)n;
            if (result <= cap && WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, v, len, out, n, NULL, NULL) != n) result = 0;
        }
    }
    HeapFree(GetProcessHeap(), 0, w);
    return result;
}

size_t proven_sys_fs_final_name(proven_sys_file_handle_t file, char *out, size_t cap, bool *unsupported) {
    return pv_final_name_handle((HANDLE)file.handle, out, cap, unsupported);
}

size_t proven_sys_fs_dirh_final_name(proven_sys_dirh_t dir, char *out, size_t cap, bool *unsupported) {
    return pv_final_name_handle((HANDLE)dir.handle, out, cap, unsupported);
}

proven_sys_dirh_t proven_sys_fs_dirh_dup(proven_sys_dirh_t dir, proven_sys_fs_open_result_t *reason) {
    if (!dir.handle || !pv_nt()) { if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR; return (proven_sys_dirh_t){ 0 }; }
    NTSTATUS st;
    HANDLE h = pv_open((HANDLE)dir.handle, L"", 0, FILE_LIST_DIRECTORY | FILE_TRAVERSE | FILE_READ_ATTRIBUTES,
                       PV_FILE_OPEN, PV_DIRECTORY_FILE, &st);
    if (!h) { if (reason) *reason = pv_reason(st); return (proven_sys_dirh_t){ 0 }; }
    if (reason) *reason = PROVEN_SYS_FS_OPEN_OK;
    return (proven_sys_dirh_t){ .handle = h };
}

proven_sys_fs_open_result_t proven_sys_fs_is_owner_only_dirh(proven_sys_dirh_t dir, bool *out) {
    if (!out) return PROVEN_SYS_FS_OPEN_ERROR;
    *out = false;
    if (!dir.handle) return PROVEN_SYS_FS_OPEN_ERROR;
    return pv_judge_handle((HANDLE)dir.handle, out);
}

typedef struct {
    ULONGLONG     VolumeSerialNumber;
    unsigned char FileId[16];
} pv_file_id_info_t;

static uint64_t pv_rd_u64_le(const unsigned char *p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= ((uint64_t)p[i]) << (i * 8);
    return v;
}

static proven_sys_fs_open_result_t pv_obj_id_handle(HANDLE h, proven_sys_fs_obj_id_t *out) {
    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(h, &info)) return open_reason(GetLastError());
    pv_file_id_info_t id128;
    if (GetFileInformationByHandleEx(h, (FILE_INFO_BY_HANDLE_CLASS)18, &id128, (DWORD)sizeof id128)) {
        out->volume_id = (uint64_t)id128.VolumeSerialNumber;
        out->file_id_lo = pv_rd_u64_le(id128.FileId);
        out->file_id_hi = pv_rd_u64_le(id128.FileId + 8);
    } else {
        out->volume_id = (uint64_t)info.dwVolumeSerialNumber;
        out->file_id_lo = ((uint64_t)info.nFileIndexHigh << 32) | (uint64_t)info.nFileIndexLow;
        out->file_id_hi = 0u;
    }
    out->nlink = (uint64_t)info.nNumberOfLinks;
    DWORD fs_flags = 0;
    wchar_t fs_name[32] = {0};
    out->reliable = GetVolumeInformationByHandleW(h, NULL, 0, NULL, NULL, &fs_flags, fs_name, 32) &&
                    (fs_flags & FILE_SUPPORTS_OPEN_BY_FILE_ID) != 0 &&
                    !pv_weq_ci(fs_name, L"FAT") &&
                    !pv_weq_ci(fs_name, L"FAT32") &&
                    !pv_weq_ci(fs_name, L"EXFAT");
    return PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_obj_id_file(proven_sys_file_handle_t file, proven_sys_fs_obj_id_t *out) {
    if (!out || !file.handle) return PROVEN_SYS_FS_OPEN_ERROR;
    return pv_obj_id_handle((HANDLE)file.handle, out);
}

proven_sys_fs_open_result_t proven_sys_fs_obj_id_dirh(proven_sys_dirh_t dir, proven_sys_fs_obj_id_t *out) {
    if (!out || !dir.handle) return PROVEN_SYS_FS_OPEN_ERROR;
    return pv_obj_id_handle((HANDLE)dir.handle, out);
}

proven_sys_fs_open_result_t proven_sys_fs_obj_id_path(const char *path, proven_sys_fs_obj_id_t *out) {
    if (!out || !path) return PROVEN_SYS_FS_OPEN_ERROR;
    wchar_t *wpath = utf8_to_wide_alloc(path);
    if (!wpath) return PROVEN_SYS_FS_OPEN_ERROR;
    HANDLE h = CreateFileW(wpath, FILE_READ_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    const DWORD e = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    HeapFree(GetProcessHeap(), 0, wpath);
    if (h == INVALID_HANDLE_VALUE) return open_reason(e);
    proven_sys_fs_open_result_t r = pv_obj_id_handle(h, out);
    CloseHandle(h);
    return r;
}

static size_t pv_readlink_handle(HANDLE h, char *out, size_t cap, proven_sys_fs_open_result_t *reason) {
    const DWORD a = pv_attrs(h);
    if (a == INVALID_FILE_ATTRIBUTES) {
        if (reason) *reason = open_reason(GetLastError());
        return 0;
    }
    if ((a & FILE_ATTRIBUTE_REPARSE_POINT) == 0) {
        if (reason) *reason = PROVEN_SYS_FS_OPEN_NOT_LINK;
        return 0;
    }
    _Alignas(8) unsigned char rbuf[16384];
    DWORD bytes_ret = 0;
    if (!DeviceIoControl(h, PV_FSCTL_GET_REPARSE_POINT_CMD, NULL, 0, rbuf, (DWORD)sizeof rbuf, &bytes_ret, NULL)) {
        if (reason) *reason = open_reason(GetLastError());
        return 0;
    }
    if (bytes_ret < 16u) {
        if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR;
        return 0;
    }
    const uint32_t tag = pv_rd_u32(rbuf);
    size_t hdr_base = 0;
    if (tag == PV_REPARSE_TAG_SYMLINK) {
        if (bytes_ret < 20u) { if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR; return 0; }
        hdr_base = 20u;
    } else if (tag == PV_REPARSE_TAG_MOUNT_POINT) {
        hdr_base = 16u;
    } else {
        if (reason) *reason = PROVEN_SYS_FS_OPEN_UNSUPPORTED;
        return 0;
    }
    const uint16_t sub_off = pv_rd_u16(rbuf + 8);
    const uint16_t sub_len = pv_rd_u16(rbuf + 10);
    const uint16_t prt_off = pv_rd_u16(rbuf + 12);
    const uint16_t prt_len = pv_rd_u16(rbuf + 14);
    uint16_t use_off = prt_len > 0 ? prt_off : sub_off;
    uint16_t use_len = prt_len > 0 ? prt_len : sub_len;
    const bool from_sub = prt_len == 0;
    if ((use_off & 1u) != 0u || (use_len & 1u) != 0u ||
        hdr_base + (size_t)use_off + (size_t)use_len > (size_t)bytes_ret) {
        if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR;
        return 0;
    }
    const wchar_t *wsrc = (const wchar_t *)(const void *)(rbuf + hdr_base + use_off);
    int wcount = (int)(use_len / 2u);
    wchar_t stack_tmp[8192];
    if (from_sub && wcount >= 8 && wcsncmp(wsrc, L"\\??\\UNC\\", 8) == 0 && (size_t)(wcount - 6) <= 8192u) {
        stack_tmp[0] = L'\\';
        stack_tmp[1] = L'\\';
        memcpy(stack_tmp + 2, wsrc + 8, (size_t)(wcount - 8) * sizeof(wchar_t));
        wsrc = stack_tmp;
        wcount = wcount - 6;
    } else if (from_sub && wcount >= 4 && wcsncmp(wsrc, L"\\??\\", 4) == 0) {
        wsrc += 4;
        wcount -= 4;
    }
    if (wcount == 0) {
        if (reason) *reason = PROVEN_SYS_FS_OPEN_OK;
        return 0;
    }
    const int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wsrc, wcount, NULL, 0, NULL, NULL);
    if (n <= 0) {
        if (reason) *reason = (GetLastError() == ERROR_NO_UNICODE_TRANSLATION)
            ? PROVEN_SYS_FS_OPEN_INVALID_ENCODING : PROVEN_SYS_FS_OPEN_ERROR;
        return 0;
    }
    size_t res = (size_t)n;
    if (res <= cap) {
        if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wsrc, wcount, out, n, NULL, NULL) != n) {
            if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR;
            return 0;
        }
    }
    if (reason) *reason = PROVEN_SYS_FS_OPEN_OK;
    return res;
}

#define PV_FSCTL_SET_REPARSE_POINT_CMD 0x000900A4u

/* A junction is made again from its own reparse data, which needs no privilege; a symbolic link
 * keeps its kind, which cannot be asked of a target that is not there (yet). */
proven_sys_fs_open_result_t proven_sys_fs_copy_link_at(proven_sys_dirh_t from, const char *name, const char *target,
                                                       proven_sys_dirh_t to, const char *new_name, const char *new_path) {
    pv_name_t n, nn;
    if (!from.handle || !to.handle || !pv_nt() || !pv_name(name, &n) || !pv_name(new_name, &nn)) return PROVEN_SYS_FS_OPEN_ERROR;
    NTSTATUS st;
    HANDLE h = pv_open((HANDLE)from.handle, n.w, n.bytes, FILE_READ_ATTRIBUTES, PV_FILE_OPEN, 0, &st);
    if (!h) return pv_reason(st);
    const DWORD a = pv_attrs(h);
    _Alignas(8) unsigned char rbuf[16384];
    DWORD got = 0;
    const bool read = DeviceIoControl(h, PV_FSCTL_GET_REPARSE_POINT_CMD, NULL, 0, rbuf, (DWORD)sizeof rbuf, &got, NULL) != 0;
    CloseHandle(h);
    if (a == INVALID_FILE_ATTRIBUTES || !read || got < 8u || got - 8u < pv_rd_u16(rbuf + 4)) return PROVEN_SYS_FS_OPEN_ERROR;
    if (pv_rd_u32(rbuf) != PV_REPARSE_TAG_MOUNT_POINT)
        return win_symlink(target, new_path, (a & FILE_ATTRIBUTE_DIRECTORY) != 0);

    const proven_sys_fs_open_result_t made = proven_sys_fs_mkdir_at(to, new_name, false);
    if (made != PROVEN_SYS_FS_OPEN_OK) return made;
    h = pv_open((HANDLE)to.handle, nn.w, nn.bytes, FILE_WRITE_DATA | FILE_WRITE_ATTRIBUTES, PV_FILE_OPEN, 0, &st);
    proven_sys_fs_open_result_t why = h ? PROVEN_SYS_FS_OPEN_OK : pv_reason(st);
    if (h) {
        DWORD none = 0;
        if (!DeviceIoControl(h, PV_FSCTL_SET_REPARSE_POINT_CMD, rbuf, 8u + (DWORD)pv_rd_u16(rbuf + 4), NULL, 0, &none, NULL))
            why = win_link_refusal(GetLastError());
        CloseHandle(h);
    }
    if (why != PROVEN_SYS_FS_OPEN_OK) (void)proven_sys_fs_remove_at(to, new_name, true);   /* the empty directory */
    return why;
}

size_t proven_sys_fs_readlink_at(proven_sys_dirh_t dir, const char *name, char *out, size_t cap,
                                 proven_sys_fs_open_result_t *reason) {
    pv_name_t n;
    if (!dir.handle || !name || !pv_nt() || !pv_name(name, &n)) {
        if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR;
        return 0;
    }
    NTSTATUS st;
    HANDLE h = pv_open((HANDLE)dir.handle, n.w, n.bytes, FILE_READ_ATTRIBUTES | SYNCHRONIZE, PV_FILE_OPEN, 0, &st);
    if (!h) { if (reason) *reason = pv_reason(st); return 0; }
    size_t r = pv_readlink_handle(h, out, cap, reason);
    CloseHandle(h);
    return r;
}

size_t proven_sys_fs_readlink(const char *path, char *out, size_t cap,
                              proven_sys_fs_open_result_t *reason) {
    if (!path) { if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR; return 0; }
    wchar_t *wpath = utf8_to_wide_alloc(path);
    if (!wpath) { if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR; return 0; }
    HANDLE h = CreateFileW(wpath, FILE_READ_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    const DWORD e = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    HeapFree(GetProcessHeap(), 0, wpath);
    if (h == INVALID_HANDLE_VALUE) { if (reason) *reason = open_reason(e); return 0; }
    size_t r = pv_readlink_handle(h, out, cap, reason);
    CloseHandle(h);
    return r;
}

proven_sys_fs_open_result_t proven_sys_fs_chmod_at(proven_sys_dirh_t dir, const char *name, unsigned int perms) {
    pv_name_t n;
    if (!dir.handle || !name || !pv_nt() || !pv_name(name, &n)) return PROVEN_SYS_FS_OPEN_ERROR;
    NTSTATUS st;
    HANDLE h = pv_open((HANDLE)dir.handle, n.w, n.bytes,
                       FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES, PV_FILE_OPEN, 0, &st);
    if (!h) return pv_reason(st);
    const DWORD a = pv_attrs(h);
    if (a == INVALID_FILE_ATTRIBUTES) {
        DWORD e = GetLastError();
        CloseHandle(h);
        return open_reason(e);
    }
    if (a & FILE_ATTRIBUTE_REPARSE_POINT) {
        CloseHandle(h);
        return PROVEN_SYS_FS_OPEN_IS_LINK;
    }
    FILE_BASIC_INFO info;
    if (!GetFileInformationByHandleEx(h, FileBasicInfo, &info, sizeof info)) {
        DWORD e = GetLastError();
        CloseHandle(h);
        return open_reason(e);
    }
    if (!(perms & 0200u)) info.FileAttributes |= FILE_ATTRIBUTE_READONLY;
    else info.FileAttributes &= (DWORD)~((DWORD)FILE_ATTRIBUTE_READONLY);
    if (info.FileAttributes == 0) info.FileAttributes = FILE_ATTRIBUTE_NORMAL;
    const BOOL ok = SetFileInformationByHandle(h, FileBasicInfo, &info, sizeof info);
    const DWORD e = ok ? 0 : GetLastError();
    CloseHandle(h);
    return ok ? PROVEN_SYS_FS_OPEN_OK : path_refusal(e);
}

#define PV_MUTABLE_ATTRS (PROVEN_SYS_FS_ATTR_READONLY | PROVEN_SYS_FS_ATTR_HIDDEN | \
                          PROVEN_SYS_FS_ATTR_SYSTEM   | PROVEN_SYS_FS_ATTR_ARCHIVE)

static proven_sys_fs_open_result_t pv_apply_attrs_handle(HANDLE h, unsigned int mask, unsigned int values) {
    FILE_BASIC_INFO info;
    if (!GetFileInformationByHandleEx(h, FileBasicInfo, &info, sizeof info)) return open_reason(GetLastError());
    static const struct { unsigned int pub; DWORD win; } map[] = {
        { PROVEN_SYS_FS_ATTR_READONLY, FILE_ATTRIBUTE_READONLY },
        { PROVEN_SYS_FS_ATTR_HIDDEN,   FILE_ATTRIBUTE_HIDDEN   },
        { PROVEN_SYS_FS_ATTR_SYSTEM,   FILE_ATTRIBUTE_SYSTEM   },
        { PROVEN_SYS_FS_ATTR_ARCHIVE,  FILE_ATTRIBUTE_ARCHIVE  }
    };
    for (size_t i = 0; i < sizeof map / sizeof map[0]; ++i) {
        if (mask & map[i].pub) {
            if (values & map[i].pub) info.FileAttributes |= map[i].win;
            else info.FileAttributes &= (DWORD)~map[i].win;
        }
    }
    if (info.FileAttributes == 0) info.FileAttributes = FILE_ATTRIBUTE_NORMAL;
    return SetFileInformationByHandle(h, FileBasicInfo, &info, sizeof info)
        ? PROVEN_SYS_FS_OPEN_OK : path_refusal(GetLastError());
}

proven_sys_fs_open_result_t proven_sys_fs_set_attrs(proven_sys_file_handle_t handle,
                                                    unsigned int mask, unsigned int values) {
    if (!handle.handle || (mask & ~PROVEN_SYS_FS_ATTR_ALL) != 0u) return PROVEN_SYS_FS_OPEN_ERROR;
    if ((mask & ~PV_MUTABLE_ATTRS) != 0u) return PROVEN_SYS_FS_OPEN_UNSUPPORTED;
    if (mask == 0u) return PROVEN_SYS_FS_OPEN_OK;
    return pv_apply_attrs_handle((HANDLE)handle.handle, mask, values);
}

proven_sys_fs_open_result_t proven_sys_fs_set_attrs_at(proven_sys_dirh_t dir, const char *name,
                                                       unsigned int mask, unsigned int values) {
    pv_name_t n;
    if (!dir.handle || !name || (mask & ~PROVEN_SYS_FS_ATTR_ALL) != 0u || !pv_nt() || !pv_name(name, &n)) {
        return PROVEN_SYS_FS_OPEN_ERROR;
    }
    if ((mask & ~PV_MUTABLE_ATTRS) != 0u) return PROVEN_SYS_FS_OPEN_UNSUPPORTED;
    NTSTATUS st;
    HANDLE h = pv_open((HANDLE)dir.handle, n.w, n.bytes,
                       FILE_READ_ATTRIBUTES | (mask ? FILE_WRITE_ATTRIBUTES : 0u), PV_FILE_OPEN, 0, &st);
    if (!h) return pv_reason(st);
    const DWORD a = pv_attrs(h);
    proven_sys_fs_open_result_t r;
    if (a == INVALID_FILE_ATTRIBUTES) r = open_reason(GetLastError());
    else if (a & FILE_ATTRIBUTE_REPARSE_POINT) r = PROVEN_SYS_FS_OPEN_IS_LINK;
    else if (mask == 0u) r = PROVEN_SYS_FS_OPEN_OK;
    else r = pv_apply_attrs_handle(h, mask, values);
    CloseHandle(h);
    return r;
}

static proven_sys_fs_open_result_t pv_statfs_handle(HANDLE h, proven_sys_fs_statfs_t *out) {
    DWORD max_comp = 0;
    DWORD fs_flags = 0;
    if (!GetVolumeInformationByHandleW(h, NULL, 0, NULL, &max_comp, &fs_flags, NULL, 0)) {
        return open_reason(GetLastError());
    }
    const DWORD need = GetFinalPathNameByHandleW(h, NULL, 0, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (need == 0) return open_reason(GetLastError());
    wchar_t *wpath = HeapAlloc(GetProcessHeap(), 0, ((size_t)need + 1) * sizeof(wchar_t));
    wchar_t *vol_root = HeapAlloc(GetProcessHeap(), 0, ((size_t)need + 8) * sizeof(wchar_t));
    if (!wpath || !vol_root) {
        if (wpath) HeapFree(GetProcessHeap(), 0, wpath);
        if (vol_root) HeapFree(GetProcessHeap(), 0, vol_root);
        return PROVEN_SYS_FS_OPEN_ERROR;
    }
    const DWORD got = GetFinalPathNameByHandleW(h, wpath, need + 1, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    DWORD e = 0;
    bool ok = got > 0 && got <= need && GetVolumePathNameW(wpath, vol_root, need + 8);
    if (!ok) e = GetLastError();
    ULARGE_INTEGER avail = {0}, total = {0}, free_bytes = {0};
    DWORD spc = 1, bps = 4096, nc = 0, tc = 0;
    if (ok && !GetDiskFreeSpaceExW(vol_root, &avail, &total, &free_bytes)) { ok = false; e = GetLastError(); }
    if (ok && !GetDiskFreeSpaceW(vol_root, &spc, &bps, &nc, &tc)) { spc = 1; bps = 4096; }
    const wchar_t *drive_arg = vol_root;
    wchar_t unc_tmp[4096];
    if (ok) {
        size_t vlen = wcslen(vol_root);
        if (vlen >= 8 && wcsncmp(vol_root, L"\\\\?\\UNC\\", 8) == 0 && (vlen - 6) < 4096u) {
            unc_tmp[0] = L'\\'; unc_tmp[1] = L'\\';
            memcpy(unc_tmp + 2, vol_root + 8, (vlen - 7) * sizeof(wchar_t));
            drive_arg = unc_tmp;
        } else if (vlen >= 4 && wcsncmp(vol_root, L"\\\\?\\", 4) == 0) {
            drive_arg = vol_root + 4;
        }
    }
    const UINT dtype = ok ? GetDriveTypeW(drive_arg) : DRIVE_UNKNOWN;
    HeapFree(GetProcessHeap(), 0, wpath);
    HeapFree(GetProcessHeap(), 0, vol_root);
    if (!ok) return open_reason(e);

    out->total_bytes = (uint64_t)total.QuadPart;
    out->free_bytes = (uint64_t)free_bytes.QuadPart;
    out->avail_bytes = (uint64_t)avail.QuadPart;
    out->block_size = (uint64_t)spc * (uint64_t)bps;
    out->max_name_bytes = (uint32_t)max_comp;
    uint32_t flags = 0u;
    if (fs_flags & FILE_READ_ONLY_VOLUME)        flags |= PROVEN_SYS_FS_STATFS_READ_ONLY;
    if (fs_flags & FILE_CASE_SENSITIVE_SEARCH)   flags |= PROVEN_SYS_FS_STATFS_CASE_SENSITIVE;
    if (dtype == DRIVE_REMOTE)                   flags |= PROVEN_SYS_FS_STATFS_REMOTE;
    if (fs_flags & FILE_SUPPORTS_OPEN_BY_FILE_ID) flags |= PROVEN_SYS_FS_STATFS_SUPPORTS_FILE_IDS;
    if (fs_flags & FILE_SUPPORTS_REPARSE_POINTS) flags |= PROVEN_SYS_FS_STATFS_SUPPORTS_SYMLINKS;
    if (fs_flags & FILE_PERSISTENT_ACLS)         flags |= PROVEN_SYS_FS_STATFS_SUPPORTS_PERMS;
    out->flags = flags;
    return PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_statfs_dirh(proven_sys_dirh_t dir, proven_sys_fs_statfs_t *out) {
    if (!dir.handle || !out) return PROVEN_SYS_FS_OPEN_ERROR;
    return pv_statfs_handle((HANDLE)dir.handle, out);
}

proven_sys_fs_open_result_t proven_sys_fs_statfs_file(proven_sys_file_handle_t handle, proven_sys_fs_statfs_t *out) {
    if (!handle.handle || !out) return PROVEN_SYS_FS_OPEN_ERROR;
    return pv_statfs_handle((HANDLE)handle.handle, out);
}

proven_sys_fs_open_result_t proven_sys_fs_statfs(const char *path, proven_sys_fs_statfs_t *out) {
    if (!path || !out) return PROVEN_SYS_FS_OPEN_ERROR;
    wchar_t *wpath = utf8_to_wide_alloc(path);
    if (!wpath) return PROVEN_SYS_FS_OPEN_ERROR;
    HANDLE h = CreateFileW(wpath, FILE_READ_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    const DWORD e = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    HeapFree(GetProcessHeap(), 0, wpath);
    if (h == INVALID_HANDLE_VALUE) return open_reason(e);
    proven_sys_fs_open_result_t r = pv_statfs_handle(h, out);
    CloseHandle(h);
    return r;
}

proven_sys_fs_open_result_t proven_sys_fs_make_owner_only_at(proven_sys_dirh_t dir, const char *name) {
    pv_name_t n;
    if (!dir.handle || !name || !pv_nt() || !pv_name(name, &n)) return PROVEN_SYS_FS_OPEN_ERROR;
    NTSTATUS st;
    HANDLE h = pv_open((HANDLE)dir.handle, n.w, n.bytes,
                       FILE_READ_ATTRIBUTES | WRITE_OWNER | WRITE_DAC, PV_FILE_OPEN, 0, &st);
    if (!h) return pv_reason(st);
    const DWORD a = pv_attrs(h);
    pv_owner_only_t oo;
    proven_sys_fs_open_result_t r = PROVEN_SYS_FS_OPEN_OK;
    if (a == INVALID_FILE_ATTRIBUTES) {
        r = open_reason(GetLastError());
    } else if (a & FILE_ATTRIBUTE_REPARSE_POINT) {
        r = PROVEN_SYS_FS_OPEN_IS_LINK;
    } else {
        SECURITY_DESCRIPTOR *sd = pv_owner_only_sd(&oo, (a & FILE_ATTRIBUTE_DIRECTORY) != 0);
        if (!sd) r = PROVEN_SYS_FS_OPEN_ERROR;
        else if (!SetKernelObjectSecurity(h, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION |
                                             PROTECTED_DACL_SECURITY_INFORMATION, sd)) {
            r = open_reason(GetLastError());
        }
    }
    CloseHandle(h);
    return r;
}

proven_sys_fs_open_result_t proven_sys_fs_is_owner_only_at(proven_sys_dirh_t dir, const char *name, bool *out) {
    if (!out) return PROVEN_SYS_FS_OPEN_ERROR;
    *out = false;
    pv_name_t n;
    if (!dir.handle || !name || !pv_nt() || !pv_name(name, &n)) return PROVEN_SYS_FS_OPEN_ERROR;
    NTSTATUS st;
    HANDLE h = pv_open((HANDLE)dir.handle, n.w, n.bytes,
                       FILE_READ_ATTRIBUTES | READ_CONTROL, PV_FILE_OPEN, 0, &st);
    if (!h) return pv_reason(st);
    const DWORD a = pv_attrs(h);
    proven_sys_fs_open_result_t r;
    if (a == INVALID_FILE_ATTRIBUTES) r = open_reason(GetLastError());
    else if (a & FILE_ATTRIBUTE_REPARSE_POINT) r = PROVEN_SYS_FS_OPEN_IS_LINK;
    else r = pv_judge_handle(h, out);
    CloseHandle(h);
    return r;
}

static size_t win_wide_to_utf8_out(const wchar_t *w, int wlen, char *out, size_t cap,
                                   proven_sys_fs_open_result_t *reason) {
    if (!w || wlen <= 0) {
        if (reason) *reason = PROVEN_SYS_FS_OPEN_NOT_FOUND;
        return 0;
    }
    const int need = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, w, wlen, NULL, 0, NULL, NULL);
    if (need <= 0) {
        if (reason) *reason = (GetLastError() == ERROR_NO_UNICODE_TRANSLATION)
            ? PROVEN_SYS_FS_OPEN_INVALID_ENCODING : PROVEN_SYS_FS_OPEN_ERROR;
        return 0;
    }
    size_t res = (size_t)need;
    if (res <= cap && out) {
        if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, w, wlen, out, need, NULL, NULL) != need) {
            if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR;
            return 0;
        }
    }
    if (reason) *reason = PROVEN_SYS_FS_OPEN_OK;
    return res;
}

proven_sys_fs_open_result_t proven_sys_fs_roots(proven_sys_fs_root_cb_t cb, void *ctx) {
    if (!cb) return PROVEN_SYS_FS_OPEN_ERROR;
    wchar_t drives[512];
    DWORD got = GetLogicalDriveStringsW((DWORD)(sizeof drives / sizeof drives[0]), drives);
    if (got == 0 || got >= (DWORD)(sizeof drives / sizeof drives[0])) return open_reason(GetLastError());
    for (const wchar_t *root = drives; *root; root += wcslen(root) + 1) {
        size_t rlen = wcslen(root);
        if (rlen < 2 || root[1] != L':') continue;
        UINT dtype = GetDriveTypeW(root);
        if (dtype == DRIVE_NO_ROOT_DIR || dtype == DRIVE_UNKNOWN) continue;

        proven_sys_fs_root_kind_t k = PROVEN_SYS_FS_ROOT_UNKNOWN;
        wchar_t wlabel[MAX_PATH + 1] = L"";
        if (dtype == DRIVE_FIXED) {
            k = PROVEN_SYS_FS_ROOT_FIXED;
            if (!GetVolumeInformationW(root, wlabel, MAX_PATH + 1, NULL, NULL, NULL, NULL, 0)) wlabel[0] = L'\0';
        } else if (dtype == DRIVE_REMOVABLE) {
            k = PROVEN_SYS_FS_ROOT_REMOVABLE;
        } else if (dtype == DRIVE_REMOTE) {
            k = PROVEN_SYS_FS_ROOT_REMOTE;
        } else if (dtype == DRIVE_CDROM) {
            k = PROVEN_SYS_FS_ROOT_OPTICAL;
        } else if (dtype == DRIVE_RAMDISK) {
            k = PROVEN_SYS_FS_ROOT_RAM;
        }

        char drive_ch = (char)root[0];
        if (drive_ch >= 'a' && drive_ch <= 'z') drive_ch = (char)(drive_ch - 'a' + 'A');
        char upath[4] = { drive_ch, ':', '/', '\0' };
        char ulabel[MAX_PATH * 3 + 8];
        if (wlabel[0]) {
            char vbuf[MAX_PATH * 3 + 1];
            int vn = WideCharToMultiByte(CP_UTF8, 0, wlabel, -1, vbuf, (int)sizeof vbuf, NULL, NULL);
            if (vn > 1) {
                size_t cp_len = (size_t)(vn - 1);
                if (cp_len + 4u > sizeof ulabel) cp_len = sizeof ulabel - 4u;
                ulabel[0] = drive_ch; ulabel[1] = ':'; ulabel[2] = ' ';
                memcpy(ulabel + 3, vbuf, cp_len);
                ulabel[3 + cp_len] = '\0';
            } else {
                ulabel[0] = drive_ch; ulabel[1] = ':'; ulabel[2] = '\0';
            }
        } else {
            ulabel[0] = drive_ch; ulabel[1] = ':'; ulabel[2] = '\0';
        }
        ulabel[sizeof ulabel - 1] = '\0';

        proven_sys_fs_root_entry_t e = {
            .path = upath, .path_len = 3u,
            .label = ulabel, .label_len = strlen(ulabel),
            .kind = k, .writable = (k != PROVEN_SYS_FS_ROOT_OPTICAL)
        };
        if (!cb(ctx, &e)) break;
    }
    return PROVEN_SYS_FS_OPEN_OK;
}

typedef HRESULT (WINAPI *pv_SHGetKnownFolderPath_t)(const GUID *, DWORD, HANDLE, PWSTR *);
typedef void (WINAPI *pv_CoTaskMemFree_t)(void *);
static pv_SHGetKnownFolderPath_t pv_SHGetKnownFolderPath;
static pv_CoTaskMemFree_t pv_CoTaskMemFree;
static INIT_ONCE pv_shell_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK pv_shell_load(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    HMODULE sh = LoadLibraryW(L"shell32.dll");
    HMODULE ol = LoadLibraryW(L"ole32.dll");
    if (sh) pv_SHGetKnownFolderPath = (pv_SHGetKnownFolderPath_t)(void *)GetProcAddress(sh, "SHGetKnownFolderPath");
    if (ol) pv_CoTaskMemFree = (pv_CoTaskMemFree_t)(void *)GetProcAddress(ol, "CoTaskMemFree");
    return TRUE;
}

size_t proven_sys_fs_known_dir(proven_sys_fs_known_dir_t kind, char *out, size_t cap,
                               proven_sys_fs_open_result_t *reason) {
    if (kind == PROVEN_SYS_FS_KNOWN_TEMP) {
        size_t tlen = 0;
        if (proven_sys_fs_temp_dir(out ? out : (char[1]){0}, out ? cap : 0, &tlen)) {
            if (reason) *reason = PROVEN_SYS_FS_OPEN_OK;
            return tlen;
        }
        if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR;
        return 0;
    }

    static const GUID g_profile   = {0x5E6C858F,0x0E22,0x4760,{0x9A,0xFE,0xEA,0x33,0x17,0xB6,0x71,0x73}};
    static const GUID g_desktop   = {0xB4BFCC3A,0xDB2C,0x424C,{0xB0,0x29,0x7F,0xE9,0x9A,0x87,0xC6,0x41}};
    static const GUID g_documents = {0xFDD39AD0,0x238F,0x46AF,{0xAD,0xB4,0x6C,0x85,0x48,0x03,0x69,0xC7}};
    static const GUID g_downloads = {0x374DE290,0x123F,0x4565,{0x91,0x64,0x39,0xC4,0x92,0x5E,0x46,0x7B}};
    static const GUID g_pictures  = {0x33E28130,0x4E1E,0x4676,{0x83,0x5A,0x98,0x39,0x5C,0x3B,0xC3,0xBB}};
    static const GUID g_videos    = {0x18989B1D,0x99B5,0x455B,{0x84,0x1C,0xAB,0x7C,0x74,0xE4,0xDD,0xFC}};
    static const GUID g_music     = {0x4BD8D571,0x6D19,0x48D3,{0xBE,0x97,0x42,0x22,0x20,0x08,0x0E,0x43}};
    static const GUID g_roaming   = {0x3EB685DB,0x65F9,0x4CF6,{0xA0,0x3A,0xE3,0xEF,0x65,0x72,0x9F,0x3D}};
    static const GUID g_local     = {0xF1B32785,0x6FBA,0x4FCF,{0x9D,0x55,0x7B,0x8E,0x7F,0x15,0x70,0x91}};

    const GUID *fid = NULL;
    const wchar_t *env_fb = NULL;
    const wchar_t *sub_fb = NULL;
    switch (kind) {
        case PROVEN_SYS_FS_KNOWN_HOME:      fid = &g_profile;   env_fb = L"USERPROFILE"; break;
        case PROVEN_SYS_FS_KNOWN_DESKTOP:   fid = &g_desktop;   sub_fb = L"Desktop";     break;
        case PROVEN_SYS_FS_KNOWN_DOCUMENTS: fid = &g_documents; sub_fb = L"Documents";   break;
        case PROVEN_SYS_FS_KNOWN_DOWNLOADS: fid = &g_downloads; sub_fb = L"Downloads";   break;
        case PROVEN_SYS_FS_KNOWN_PICTURES:  fid = &g_pictures;  sub_fb = L"Pictures";    break;
        case PROVEN_SYS_FS_KNOWN_VIDEOS:    fid = &g_videos;    sub_fb = L"Videos";      break;
        case PROVEN_SYS_FS_KNOWN_MUSIC:     fid = &g_music;     sub_fb = L"Music";       break;
        case PROVEN_SYS_FS_KNOWN_CONFIG:    fid = &g_roaming;   env_fb = L"APPDATA";     break;
        case PROVEN_SYS_FS_KNOWN_DATA:      fid = &g_local;     env_fb = L"LOCALAPPDATA";break;
        case PROVEN_SYS_FS_KNOWN_CACHE:     fid = &g_local;     env_fb = L"LOCALAPPDATA";break;
        default:
            if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR;
            return 0;
    }

    (void)InitOnceExecuteOnce(&pv_shell_once, pv_shell_load, NULL, NULL);
    if (pv_SHGetKnownFolderPath && pv_CoTaskMemFree) {
        PWSTR w = NULL;
        if (SUCCEEDED(pv_SHGetKnownFolderPath(fid, 0x00004000u /* KF_FLAG_DONT_VERIFY */, NULL, &w)) && w) {
            size_t r = win_wide_to_utf8_out(w, (int)wcslen(w), out, cap, reason);
            pv_CoTaskMemFree(w);
            if (r > 0) return r;
        }
    }

    wchar_t wfb[2048];
    if (env_fb) {
        DWORD n = GetEnvironmentVariableW(env_fb, wfb, 2048);
        if (n > 0 && n < 2048) return win_wide_to_utf8_out(wfb, (int)n, out, cap, reason);
    }
    if (sub_fb) {
        DWORD n = GetEnvironmentVariableW(L"USERPROFILE", wfb, 1900);
        size_t slen = wcslen(sub_fb);
        if (n > 0 && n < 1900 && (size_t)n + 1u + slen < 2048u) {
            wfb[n] = L'\\';
            memcpy(wfb + n + 1u, sub_fb, (slen + 1u) * sizeof(wchar_t));
            return win_wide_to_utf8_out(wfb, (int)((size_t)n + 1u + slen), out, cap, reason);
        }
    }
    if (reason) *reason = PROVEN_SYS_FS_OPEN_NOT_FOUND;
    return 0;
}

size_t proven_sys_fs_absolute(const char *path, char *out, size_t cap,
                              proven_sys_fs_open_result_t *reason) {
    if (!path || !path[0]) {
        if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR;
        return 0;
    }
    wchar_t *wp = utf8_to_wide_plain(path);
    if (!wp) {
        if (reason) *reason = PROVEN_SYS_FS_OPEN_INVALID_ENCODING;
        return 0;
    }
    DWORD need = GetFullPathNameW(wp, 0, NULL, NULL);
    if (need == 0) {
        DWORD e = GetLastError();
        HeapFree(GetProcessHeap(), 0, wp);
        if (reason) *reason = open_reason(e);
        return 0;
    }
    wchar_t *wfull = HeapAlloc(GetProcessHeap(), 0, ((size_t)need + 1) * sizeof(wchar_t));
    if (!wfull) {
        HeapFree(GetProcessHeap(), 0, wp);
        if (reason) *reason = PROVEN_SYS_FS_OPEN_ERROR;
        return 0;
    }
    DWORD got = GetFullPathNameW(wp, need + 1, wfull, NULL);
    DWORD e = got == 0 ? GetLastError() : 0;
    HeapFree(GetProcessHeap(), 0, wp);
    if (got == 0 || got > need) {
        HeapFree(GetProcessHeap(), 0, wfull);
        if (reason) *reason = open_reason(e);
        return 0;
    }
    size_t res = win_wide_to_utf8_out(wfull, (int)got, out, cap, reason);
    HeapFree(GetProcessHeap(), 0, wfull);
    return res;
}

static bool win_is_sep(char c) { return c == '/' || c == '\\'; }
static bool win_is_ascii_alpha(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }

proven_sys_fs_open_result_t proven_sys_fs_is_remote(const char *path, bool *out_remote) {
    if (!out_remote) return PROVEN_SYS_FS_OPEN_ERROR;
    *out_remote = false;
    if (!path || !path[0]) return PROVEN_SYS_FS_OPEN_ERROR;

    size_t len = strlen(path);
    if ((len >= 8 && (strncmp(path, "\\\\?\\UNC\\", 8) == 0 || strncmp(path, "\\\\.\\UNC\\", 8) == 0 ||
                      strncmp(path, "\\\\?\\unc\\", 8) == 0 || strncmp(path, "\\\\.\\unc\\", 8) == 0))) {
        *out_remote = true;
        return PROVEN_SYS_FS_OPEN_OK;
    }
    if (len >= 2 && win_is_sep(path[0]) && win_is_sep(path[1])) {
        if ((len >= 4 && (path[2] == '?' || path[2] == '.') && win_is_sep(path[3]))) {
            /* \\?\X:\... or \\.\X:\... */
            if (len >= 6 && win_is_ascii_alpha(path[4]) && path[5] == ':') {
                wchar_t drv[4] = { (wchar_t)path[4], L':', L'\\', 0 };
                *out_remote = (GetDriveTypeW(drv) == DRIVE_REMOTE);
                return PROVEN_SYS_FS_OPEN_OK;
            }
            return PROVEN_SYS_FS_OPEN_OK;
        }
        *out_remote = true;
        return PROVEN_SYS_FS_OPEN_OK;
    }
    if (len >= 2 && win_is_ascii_alpha(path[0]) && path[1] == ':') {
        wchar_t drv[4] = { (wchar_t)path[0], L':', L'\\', 0 };
        *out_remote = (GetDriveTypeW(drv) == DRIVE_REMOTE);
        return PROVEN_SYS_FS_OPEN_OK;
    }
    wchar_t cwd[MAX_PATH];
    DWORD n = GetCurrentDirectoryW(MAX_PATH, cwd);
    if (n >= MAX_PATH) {
        /* A longer current directory: the full form of the path begins as it does. */
        wchar_t *full = utf8_to_wide_alloc(path);
        if (!full) return PROVEN_SYS_FS_OPEN_ERROR;
        const wchar_t *f = wcsncmp(full, L"\\\\?\\", 4) == 0 ? full + 4 : full;
        if (wcsncmp(f, L"UNC\\", 4) == 0 || (f[0] == L'\\' && f[1] == L'\\')) {
            *out_remote = true;
        } else if (f[0] && f[1] == L':') {
            wchar_t drv[4] = { f[0], L':', L'\\', 0 };
            *out_remote = (GetDriveTypeW(drv) == DRIVE_REMOTE);
        }
        HeapFree(GetProcessHeap(), 0, full);
        return PROVEN_SYS_FS_OPEN_OK;
    }
    if (n >= 2 && win_is_sep((char)cwd[0]) && win_is_sep((char)cwd[1])) {
        *out_remote = true;
        return PROVEN_SYS_FS_OPEN_OK;
    }
    if (n >= 2 && cwd[1] == L':') {
        wchar_t drv[4] = { cwd[0], L':', L'\\', 0 };
        *out_remote = (GetDriveTypeW(drv) == DRIVE_REMOTE);
    }
    return PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_on_disk_size(const char *path, uint64_t *out_bytes) {
    if (!out_bytes) return PROVEN_SYS_FS_OPEN_ERROR;
    *out_bytes = 0;
    if (!path) return PROVEN_SYS_FS_OPEN_ERROR;
    wchar_t *wp = utf8_to_wide_alloc(path);
    if (!wp) return PROVEN_SYS_FS_OPEN_ERROR;

    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExW(wp, GetFileExInfoStandard, &fa)) {
        DWORD e = GetLastError();
        HeapFree(GetProcessHeap(), 0, wp);
        return open_reason(e);
    }
    if (fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        HeapFree(GetProcessHeap(), 0, wp);
        *out_bytes = 0;
        return PROVEN_SYS_FS_OPEN_OK;
    }
    uint64_t logical = ((uint64_t)fa.nFileSizeHigh << 32) | (uint64_t)fa.nFileSizeLow;
    SetLastError(NO_ERROR);
    DWORD hi = 0;
    DWORD lo = GetCompressedFileSizeW(wp, &hi);
    uint64_t real = (lo == INVALID_FILE_SIZE && GetLastError() != NO_ERROR)
        ? logical : (((uint64_t)hi << 32) | (uint64_t)lo);

    DWORD spc = 1, bps = 4096, fc = 0, tc = 0;
    wchar_t vroot[MAX_PATH];
    if (GetVolumePathNameW(wp, vroot, MAX_PATH) && GetDiskFreeSpaceW(vroot, &spc, &bps, &fc, &tc)) {
        if (spc == 0 || bps == 0) { spc = 1; bps = 4096; }
    }
    HeapFree(GetProcessHeap(), 0, wp);
    uint64_t cluster = (uint64_t)spc * (uint64_t)bps;
    if (cluster == 0) cluster = 4096u;
    if (real == 0) *out_bytes = 0;
    else *out_bytes = ((real - 1u) / cluster + 1u) * cluster;
    return PROVEN_SYS_FS_OPEN_OK;
}

/* ---- File operations (RFC-0078 phase 4, proven/fs_ops.h) ---- */
#include <shellapi.h>
#include <shobjidl.h>

proven_sys_fs_open_result_t proven_sys_fs_copy_range(proven_sys_file_handle_t in, proven_sys_file_handle_t out,
                                                     size_t max, size_t *copied) {
    (void)in; (void)out; (void)max;
    if (copied) *copied = 0;
    return PROVEN_SYS_FS_OPEN_UNSUPPORTED;
}

/* The handle's path for a call that takes one, \\?\ kept (long paths and literal names): the DOS
 * form, else the volume GUID form; `tail` (wide, may be NULL) is joined with a backslash. */
static wchar_t *pv_handle_wpath(HANDLE h, const wchar_t *tail) {
    static const DWORD kinds[2] = { FILE_NAME_NORMALIZED | VOLUME_NAME_DOS, FILE_NAME_NORMALIZED | VOLUME_NAME_GUID };
    const size_t tl = tail ? wcslen(tail) : 0;
    for (int k = 0; k < 2; ++k) {
        const DWORD need = GetFinalPathNameByHandleW(h, NULL, 0, kinds[k]);
        if (need == 0) continue;
        wchar_t *w = HeapAlloc(GetProcessHeap(), 0, ((size_t)need + tl + 2) * sizeof(wchar_t));
        if (!w) return NULL;
        const DWORD got = GetFinalPathNameByHandleW(h, w, need + 1, kinds[k]);
        if (got == 0 || got > need) { HeapFree(GetProcessHeap(), 0, w); continue; }
        size_t n = got;
        if (tail) {
            if (n > 0 && w[n - 1] != L'\\') w[n++] = L'\\';
            for (size_t i = 0; i < tl; ++i) w[n++] = tail[i];
        }
        w[n] = 0;
        return w;
    }
    return NULL;
}

typedef struct { proven_sys_fs_copy_progress_fn fn; void *ctx; bool *cancelled; } pv_copy_cb_t;

static DWORD CALLBACK pv_copy_progress(LARGE_INTEGER total, LARGE_INTEGER done, LARGE_INTEGER stream_size,
                                       LARGE_INTEGER stream_done, DWORD stream, DWORD reason, HANDLE src,
                                       HANDLE dst, LPVOID data) {
    (void)total; (void)stream_size; (void)stream_done; (void)stream; (void)reason; (void)src; (void)dst;
    pv_copy_cb_t *cb = data;
    if (cb->fn && !cb->fn(cb->ctx, (uint64_t)done.QuadPart)) {
        *cb->cancelled = true;
        return PROGRESS_CANCEL;   /* the copy stops and CopyFileExW removes what it made */
    }
    return PROGRESS_CONTINUE;
}

proven_sys_fs_open_result_t proven_sys_fs_copy_native(proven_sys_file_handle_t in, proven_sys_dirh_t dir,
                                                      const char *name, proven_sys_fs_copy_progress_fn progress,
                                                      void *ctx, bool *cancelled) {
    bool dummy = false;
    if (!cancelled) cancelled = &dummy;
    *cancelled = false;
    if (!in.handle || !dir.handle || !name || !*name) return PROVEN_SYS_FS_OPEN_ERROR;
    wchar_t *wname = utf8_to_wide_plain(name);
    if (!wname) return PROVEN_SYS_FS_OPEN_ERROR;
    wchar_t *wsrc = pv_handle_wpath((HANDLE)in.handle, NULL);
    wchar_t *wdst = pv_handle_wpath((HANDLE)dir.handle, wname);
    HeapFree(GetProcessHeap(), 0, wname);
    proven_sys_fs_open_result_t res = PROVEN_SYS_FS_OPEN_UNSUPPORTED;   /* no usable path: copy by hand */
    if (wsrc && wdst) {
        pv_copy_cb_t cb = { .fn = progress, .ctx = ctx, .cancelled = cancelled };
        BOOL cancel_flag = FALSE;
        if (CopyFileExW(wsrc, wdst, pv_copy_progress, &cb, &cancel_flag, COPY_FILE_FAIL_IF_EXISTS)) {
            res = PROVEN_SYS_FS_OPEN_OK;
        } else {
            const DWORD e = GetLastError();
            if (*cancelled || e == ERROR_REQUEST_ABORTED) { *cancelled = true; res = PROVEN_SYS_FS_OPEN_ERROR; }
            else if (e == ERROR_NOT_SUPPORTED || e == ERROR_INVALID_FUNCTION) res = PROVEN_SYS_FS_OPEN_UNSUPPORTED;
            else res = path_refusal(e);
        }
    }
    if (wsrc) HeapFree(GetProcessHeap(), 0, wsrc);
    if (wdst) HeapFree(GetProcessHeap(), 0, wdst);
    return res;
}

proven_sys_fs_open_result_t proven_sys_fs_replace_keeping(const char *target, const char *replacement,
                                                          const char *backup) {
    if (!target || !replacement || !backup) return PROVEN_SYS_FS_OPEN_ERROR;
    wchar_t *wt = utf8_to_wide_alloc(target);
    wchar_t *wr = utf8_to_wide_alloc(replacement);
    wchar_t *wb = utf8_to_wide_alloc(backup);
    proven_sys_fs_open_result_t res = PROVEN_SYS_FS_OPEN_ERROR;
    if (wt && wr && wb) {
        BOOL ok = ReplaceFileW(wt, wr, wb, REPLACEFILE_IGNORE_MERGE_ERRORS | REPLACEFILE_IGNORE_ACL_ERRORS,
                               NULL, NULL);
        DWORD e = ok ? 0 : GetLastError();
        if (ok) {
            res = PROVEN_SYS_FS_OPEN_OK;
        } else if (e == ERROR_UNABLE_TO_MOVE_REPLACEMENT_2) {
            /* The old target was renamed to the backup and the replacement could not be moved in:
             * put the old target back, so the call fails with nothing changed. */
            (void)MoveFileExW(wb, wt, 0);
            res = PROVEN_SYS_FS_OPEN_BUSY;
        } else if (e == ERROR_UNABLE_TO_REMOVE_REPLACED) {
            res = PROVEN_SYS_FS_OPEN_DENIED;   /* nothing changed: the target is in use or read-only */
        } else if (e == ERROR_UNABLE_TO_MOVE_REPLACEMENT) {
            res = PROVEN_SYS_FS_OPEN_BUSY;     /* with a backup named, both names are as they were */
        } else {
            res = path_refusal(e);
        }
    }
    if (wt) HeapFree(GetProcessHeap(), 0, wt);
    if (wr) HeapFree(GetProcessHeap(), 0, wr);
    if (wb) HeapFree(GetProcessHeap(), 0, wb);
    return res;
}

/* The drive path in `w`: "\\?\X:\..." loses its prefix; a share or a volume GUID path is not
 * one (NULL). Writes the drive root to `root` ("X:\"). Whether the shell takes it as it is, is
 * pv_trash_plain_ok's question. */
static const wchar_t *pv_trash_plain(const wchar_t *w, wchar_t root[4]) {
    if (wcsncmp(w, L"\\\\?\\", 4) == 0) {
        if (w[4] && w[5] == L':') w += 4;
        else return NULL;                       /* \\?\UNC\ or a volume GUID path */
    }
    if (!w[0] || w[1] != L':' || (w[2] != L'\\' && w[2] != L'/')) return NULL;
    root[0] = w[0]; root[1] = L':'; root[2] = L'\\'; root[3] = 0;
    return w;
}

proven_sys_fs_open_result_t proven_sys_fs_trash_supported(const char *path, bool *out) {
    if (!path || !out) return PROVEN_SYS_FS_OPEN_ERROR;
    *out = false;
    wchar_t *w = utf8_to_wide_alloc(path);
    if (!w) return PROVEN_SYS_FS_OPEN_ERROR;
    wchar_t root[4];
    const wchar_t *plain = pv_trash_plain(w, root);
    *out = plain != NULL && GetDriveTypeW(root) == DRIVE_FIXED && !wcschr(plain + 2, L':');   /* not a stream */
    HeapFree(GetProcessHeap(), 0, w);
    return PROVEN_SYS_FS_OPEN_OK;
}

/*
 * The Recycle Bin through IFileOperation (D-103 decision 1): no window, and never a delete for
 * good. The shell tells the progress sink, before each delete, whether the item goes to the bin
 * (TSF_DELETE_RECYCLE_IF_POSSIBLE); where it would not - a file too large for the bin, a drive
 * whose bin is off - the sink aborts, and the item stays where it was. COM is reached at run
 * time (ole32 and shell32 are loaded, not linked), on a thread of its own with a single-threaded
 * apartment, as IFileOperation asks, so the caller's thread keeps whatever COM state it had.
 */
typedef HRESULT (WINAPI *pv_CoInitializeEx_t)(LPVOID, DWORD);
typedef void    (WINAPI *pv_CoUninitialize_t)(void);
typedef HRESULT (WINAPI *pv_CoCreateInstance_t)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *);
typedef HRESULT (WINAPI *pv_SHCreateItemFromParsingName_t)(PCWSTR, IBindCtx *, REFIID, void **);
static struct {
    pv_CoInitializeEx_t init;
    pv_CoUninitialize_t uninit;
    pv_CoCreateInstance_t create;
    pv_SHCreateItemFromParsingName_t item;
} pv_com;
static INIT_ONCE pv_com_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK pv_com_load(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    HMODULE ole = LoadLibraryW(L"ole32.dll");
    HMODULE sh = LoadLibraryW(L"shell32.dll");
    if (ole && sh) {
        pv_com.init = (pv_CoInitializeEx_t)(void *)GetProcAddress(ole, "CoInitializeEx");
        pv_com.uninit = (pv_CoUninitialize_t)(void *)GetProcAddress(ole, "CoUninitialize");
        pv_com.create = (pv_CoCreateInstance_t)(void *)GetProcAddress(ole, "CoCreateInstance");
        pv_com.item = (pv_SHCreateItemFromParsingName_t)(void *)GetProcAddress(sh, "SHCreateItemFromParsingName");
    }
    return TRUE;
}

/* Our own copies, so nothing links uuid.lib. */
static const GUID pv_CLSID_FileOperation = { 0x3ad05575, 0x8857, 0x4850, { 0x92, 0x77, 0x11, 0xb8, 0x5b, 0xdb, 0x8e, 0x09 } };
static const GUID pv_IID_IFileOperation  = { 0x947aab5f, 0x0a5c, 0x4c13, { 0xb4, 0xd6, 0x4b, 0xf7, 0x83, 0x6f, 0xc9, 0xf8 } };
static const GUID pv_IID_IShellItem      = { 0x43826d1e, 0xe718, 0x42ee, { 0xbc, 0x55, 0xa1, 0xe2, 0x61, 0xc3, 0x7b, 0xfe } };
static const GUID pv_IID_IFileOperationProgressSink = { 0x04b0f1a7, 0x9490, 0x44bc, { 0x96, 0xe1, 0x42, 0x96, 0xa3, 0x12, 0x52, 0xe2 } };
static const GUID pv_IID_IUnknown        = { 0x00000000, 0x0000, 0x0000, { 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };

typedef struct {
    IFileOperationProgressSink iface;   /* first: the sink pointer is the struct's */
    bool refused;                       /* a delete that would not go to the bin was aborted */
    bool posted;                        /* PostDeleteItem came */
    bool recycled;                      /* with the item now in the bin (NULL when deleted outright) */
    HRESULT hr_delete;                  /* and what it said */
} pv_sink_t;

static HRESULT STDMETHODCALLTYPE pv_sink_qi(IFileOperationProgressSink *This, REFIID riid, void **out) {
    if (IsEqualGUID(riid, &pv_IID_IUnknown) || IsEqualGUID(riid, &pv_IID_IFileOperationProgressSink)) {
        *out = This;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
/* The sink lives on the calling frame for the whole operation: counting is not needed. */
static ULONG STDMETHODCALLTYPE pv_sink_ref(IFileOperationProgressSink *This) { (void)This; return 1; }
static HRESULT STDMETHODCALLTYPE pv_sink_ok(IFileOperationProgressSink *This) { (void)This; return S_OK; }
static HRESULT STDMETHODCALLTYPE pv_sink_finish(IFileOperationProgressSink *This, HRESULT hr) { (void)This; (void)hr; return S_OK; }
static HRESULT STDMETHODCALLTYPE pv_sink_pre_rename(IFileOperationProgressSink *This, DWORD f, IShellItem *i, LPCWSTR n) {
    (void)This; (void)f; (void)i; (void)n; return S_OK;   /* none queued; recycling is reported as a delete */
}
static HRESULT STDMETHODCALLTYPE pv_sink_post_rename(IFileOperationProgressSink *This, DWORD f, IShellItem *i, LPCWSTR n,
                                                     HRESULT hr, IShellItem *c) {
    (void)This; (void)f; (void)i; (void)n; (void)hr; (void)c; return S_OK;
}
static HRESULT STDMETHODCALLTYPE pv_sink_pre_move(IFileOperationProgressSink *This, DWORD f, IShellItem *i, IShellItem *d,
                                                  LPCWSTR n) {
    (void)This; (void)f; (void)i; (void)d; (void)n; return S_OK;
}
static HRESULT STDMETHODCALLTYPE pv_sink_post_move(IFileOperationProgressSink *This, DWORD f, IShellItem *i, IShellItem *d,
                                                   LPCWSTR n, HRESULT hr, IShellItem *c) {
    (void)This; (void)f; (void)i; (void)d; (void)n; (void)hr; (void)c; return S_OK;
}
static HRESULT STDMETHODCALLTYPE pv_sink_pre_copy(IFileOperationProgressSink *This, DWORD f, IShellItem *i, IShellItem *d,
                                                  LPCWSTR n) {
    (void)This; (void)f; (void)i; (void)d; (void)n; return S_OK;
}
static HRESULT STDMETHODCALLTYPE pv_sink_post_copy(IFileOperationProgressSink *This, DWORD f, IShellItem *i, IShellItem *d,
                                                   LPCWSTR n, HRESULT hr, IShellItem *c) {
    (void)This; (void)f; (void)i; (void)d; (void)n; (void)hr; (void)c; return S_OK;
}
static HRESULT STDMETHODCALLTYPE pv_sink_pre_delete(IFileOperationProgressSink *This, DWORD flags, IShellItem *item) {
    (void)item;
    pv_sink_t *s = (pv_sink_t *)This;
    if (!(flags & TSF_DELETE_RECYCLE_IF_POSSIBLE)) {   /* it would be gone for good */
        s->refused = true;
        return E_ABORT;
    }
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE pv_sink_post_delete(IFileOperationProgressSink *This, DWORD flags, IShellItem *item,
                                                     HRESULT hr, IShellItem *made) {
    (void)flags; (void)item;
    pv_sink_t *s = (pv_sink_t *)This;
    s->posted = true;
    s->recycled = made != NULL;
    s->hr_delete = hr;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE pv_sink_pre_new(IFileOperationProgressSink *This, DWORD f, IShellItem *d, LPCWSTR n) {
    (void)This; (void)f; (void)d; (void)n; return S_OK;
}
static HRESULT STDMETHODCALLTYPE pv_sink_post_new(IFileOperationProgressSink *This, DWORD f, IShellItem *d, LPCWSTR n,
                                                  LPCWSTR t, DWORD a, HRESULT hr, IShellItem *i) {
    (void)This; (void)f; (void)d; (void)n; (void)t; (void)a; (void)hr; (void)i; return S_OK;
}
static HRESULT STDMETHODCALLTYPE pv_sink_progress(IFileOperationProgressSink *This, UINT total, UINT so_far) {
    (void)This; (void)total; (void)so_far; return S_OK;
}

static IFileOperationProgressSinkVtbl pv_sink_vtbl = {
    pv_sink_qi, pv_sink_ref, pv_sink_ref,
    pv_sink_ok, pv_sink_finish,
    pv_sink_pre_rename, pv_sink_post_rename,
    pv_sink_pre_move, pv_sink_post_move,
    pv_sink_pre_copy, pv_sink_post_copy,
    pv_sink_pre_delete, pv_sink_post_delete,
    pv_sink_pre_new, pv_sink_post_new,
    pv_sink_progress, pv_sink_ok, pv_sink_ok, pv_sink_ok,
};

/* The copy engine's own codes (sherrors.h), by value. */
#define PV_CE_REQUIRES_ELEVATION     ((HRESULT)0x80270002L)
#define PV_CE_ACCESS_DENIED_SRC      ((HRESULT)0x80270021L)
#define PV_CE_SHARING_VIOLATION_SRC  ((HRESULT)0x80270027L)
#define PV_CE_RECYCLE_BIN_NOT_FOUND  ((HRESULT)0x8027003AL)

static proven_sys_fs_open_result_t pv_hr_reason(HRESULT hr) {
    if (HRESULT_FACILITY(hr) == FACILITY_WIN32) return path_refusal((DWORD)HRESULT_CODE(hr));
    if (hr == E_ACCESSDENIED || hr == PV_CE_ACCESS_DENIED_SRC || hr == PV_CE_REQUIRES_ELEVATION) return PROVEN_SYS_FS_OPEN_DENIED;
    if (hr == PV_CE_SHARING_VIOLATION_SRC) return PROVEN_SYS_FS_OPEN_BUSY;
    if (hr == PV_CE_RECYCLE_BIN_NOT_FOUND) return PROVEN_SYS_FS_OPEN_UNSUPPORTED;
    return PROVEN_SYS_FS_OPEN_ERROR;
}

/* Items for one shell run at most: the list the shell walks, kept bounded. */
#define PV_TRASH_RUN_MAX 256u

/* `n` plain paths (pv_trash_plain_ok) to the bin, each with a sink of its own, `res[i]` each one's. */
typedef struct {
    const wchar_t *const *paths;
    size_t n;
    proven_sys_fs_open_result_t *res;
} pv_trash_job_t;

/* `a` is `b`, or holds it (or `b` holds `a`): case folded, at a separator. */
static bool pv_trash_overlap(const wchar_t *a, const wchar_t *b) {
    const size_t na = wcslen(a), nb = wcslen(b);
    const size_t n = na < nb ? na : nb;
    if (n > INT_MAX || CompareStringOrdinal(a, (int)n, b, (int)n, TRUE) != CSTR_EQUAL) return false;
    if (na == nb) return true;
    const wchar_t next = na < nb ? b[n] : a[n];
    const wchar_t last = n > 0 ? (na < nb ? a[n - 1] : b[n - 1]) : 0;
    return next == L'\\' || last == L'\\';
}

/*
 * One delete queued per item, each with its own sink, run together. What happened to each is read
 * from its sink and from whether it is still there:
 *   - its delete aborted by the sink (it would not have gone to the bin): UNSUPPORTED, left in place;
 *   - its delete done with the item the shell names in the bin: OK; done without one: ERROR;
 *   - its delete failed: the reason;
 *   - never reached (the shell stopped at an earlier failure, or the whole run was aborted): tried
 *     again in the next run - unless it is gone, which an item inside an earlier one is (NOT_FOUND).
 * A run that settles nothing gives its first item a run of its own; one that settles even that
 * ends it with the run's reason, so every item is settled and the loop ends. No run holds two items
 * where one is or holds the other: such a run did not return on Windows 11 (D-106; the inner one
 * gone, perhaps a dialog no one sees) - the later one waits for the next run, NOT_FOUND there if gone.
 */
static DWORD WINAPI pv_trash_thread(LPVOID arg) {
    pv_trash_job_t *job = arg;
    for (size_t i = 0; i < job->n; ++i) job->res[i] = PROVEN_SYS_FS_OPEN_UNSUPPORTED;
    const HRESULT hi = pv_com.init(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(hi)) return 0;   /* a new thread has no apartment yet: this is the system refusing COM */
    const size_t cap = job->n < PV_TRASH_RUN_MAX ? job->n : PV_TRASH_RUN_MAX;
    pv_sink_t *sinks = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (cap ? cap : 1) * sizeof *sinks);
    size_t *idx = HeapAlloc(GetProcessHeap(), 0, (cap ? cap : 1) * sizeof *idx);
    bool *settled = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (job->n ? job->n : 1) * sizeof *settled);
    if (!sinks || !idx || !settled) {
        for (size_t i = 0; i < job->n; ++i) job->res[i] = PROVEN_SYS_FS_OPEN_ERROR;
    } else {
        size_t left = job->n;
        bool alone = false;   /* the next run takes one item only */
        while (left > 0) {
            IFileOperation *op = NULL;
            HRESULT hr = pv_com.create(&pv_CLSID_FileOperation, NULL, CLSCTX_ALL, &pv_IID_IFileOperation, (void **)&op);
            if (SUCCEEDED(hr))
                /* No FOF_WANTNUKEWARNING: the sink, not a dialog, answers a delete that would not be undone. */
                hr = op->lpVtbl->SetOperationFlags(op, FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI |
                                                       FOF_NOCONFIRMMKDIR | FOFX_EARLYFAILURE);
            if (FAILED(hr)) {
                for (size_t i = 0; i < job->n; ++i) if (!settled[i]) job->res[i] = pv_hr_reason(hr);
                if (op) op->lpVtbl->Release(op);
                break;
            }
            size_t k = 0;
            const size_t want = alone ? 1u : cap;
            for (size_t i = 0; i < job->n && k < want; ++i) {
                if (settled[i]) continue;
                if (GetFileAttributesW(job->paths[i]) == INVALID_FILE_ATTRIBUTES) {
                    const DWORD e = GetLastError();
                    if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) {   /* inside one gone before */
                        job->res[i] = PROVEN_SYS_FS_OPEN_NOT_FOUND;
                        settled[i] = true;
                        --left;
                        continue;
                    }
                }
                bool clash = false;
                for (size_t j = 0; j < k && !clash; ++j) clash = pv_trash_overlap(job->paths[idx[j]], job->paths[i]);
                if (clash) continue;   /* the next run */
                IShellItem *item = NULL;
                HRESULT h = pv_com.item(job->paths[i], NULL, &pv_IID_IShellItem, (void **)&item);
                if (SUCCEEDED(h)) {
                    sinks[k] = (pv_sink_t){ .iface = { .lpVtbl = &pv_sink_vtbl } };
                    h = op->lpVtbl->DeleteItem(op, item, &sinks[k].iface);
                    item->lpVtbl->Release(item);
                }
                if (FAILED(h)) { job->res[i] = pv_hr_reason(h); settled[i] = true; --left; continue; }
                idx[k++] = i;
            }
            if (k == 0) { op->lpVtbl->Release(op); continue; }
            hr = op->lpVtbl->PerformOperations(op);
            op->lpVtbl->Release(op);
            size_t now = 0;
            for (size_t j = 0; j < k; ++j) {
                const size_t i = idx[j];
                const pv_sink_t *s = &sinks[j];
                const bool there = GetFileAttributesW(job->paths[i]) != INVALID_FILE_ATTRIBUTES;
                if (s->refused) {
                    job->res[i] = there ? PROVEN_SYS_FS_OPEN_UNSUPPORTED : PROVEN_SYS_FS_OPEN_ERROR;
                } else if (s->posted) {
                    job->res[i] = FAILED(s->hr_delete) ? (there ? pv_hr_reason(s->hr_delete) : PROVEN_SYS_FS_OPEN_NOT_FOUND)
                                : (!there && s->recycled) ? PROVEN_SYS_FS_OPEN_OK : PROVEN_SYS_FS_OPEN_ERROR;
                } else if (!there) {
                    job->res[i] = PROVEN_SYS_FS_OPEN_NOT_FOUND;
                } else if (k == 1) {
                    job->res[i] = FAILED(hr) ? pv_hr_reason(hr) : PROVEN_SYS_FS_OPEN_ERROR;   /* alone, and not reached */
                } else {
                    continue;   /* not reached: the next run */
                }
                settled[i] = true;
                --left;
                ++now;
            }
            alone = now == 0;
        }
    }
    if (settled) HeapFree(GetProcessHeap(), 0, settled);
    if (idx) HeapFree(GetProcessHeap(), 0, idx);
    if (sinks) HeapFree(GetProcessHeap(), 0, sinks);
    pv_com.uninit();
    return 0;
}

/* The plain paths in `job` to the bin, on a thread of its own (see above). */
static void pv_trash_run(pv_trash_job_t *job) {
    HANDLE t = CreateThread(NULL, 0, pv_trash_thread, job, 0, NULL);
    if (!t) {
        for (size_t i = 0; i < job->n; ++i) job->res[i] = PROVEN_SYS_FS_OPEN_ERROR;
        return;
    }
    (void)WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
}

static bool pv_com_ready(void) {
    (void)InitOnceExecuteOnce(&pv_com_once, pv_com_load, NULL, NULL);
    return pv_com.init && pv_com.uninit && pv_com.create && pv_com.item;
}

static wchar_t pv_up(wchar_t c) { return (c >= L'a' && c <= L'z') ? (wchar_t)(c - 32) : c; }

/* A name the shell would not take as it is: empty, a trailing dot or space, a stream (':'), or a
 * device's (CON, PRN, AUX, NUL, COM1-9, LPT1-9 and their superscript forms, with any extension). */
static bool pv_trash_odd_name(const wchar_t *s, size_t n) {
    if (n == 0 || s[n - 1] == L'.' || s[n - 1] == L' ') return true;
    for (size_t i = 0; i < n; ++i) if (s[i] == L':') return true;
    size_t b = 0;
    while (b < n && s[b] != L'.') ++b;
    while (b > 0 && s[b - 1] == L' ') --b;
    if (b == 3) {
        static const wchar_t dev[4][4] = { L"CON", L"PRN", L"AUX", L"NUL" };
        for (int d = 0; d < 4; ++d)
            if (pv_up(s[0]) == dev[d][0] && pv_up(s[1]) == dev[d][1] && pv_up(s[2]) == dev[d][2]) return true;
    }
    if (b == 4) {
        const bool com = pv_up(s[0]) == L'C' && pv_up(s[1]) == L'O' && pv_up(s[2]) == L'M';
        const bool lpt = pv_up(s[0]) == L'L' && pv_up(s[1]) == L'P' && pv_up(s[2]) == L'T';
        const wchar_t c = s[3];
        if ((com || lpt) && ((c >= L'1' && c <= L'9') || c == 0x00B9 || c == 0x00B2 || c == 0x00B3)) return true;
    }
    return false;
}

/* "X:\..." under MAX_PATH, no name in it the shell would change. */
static bool pv_trash_plain_ok(const wchar_t *p) {
    const size_t n = wcslen(p);
    if (n < 4 || n >= MAX_PATH || p[1] != L':' || p[2] != L'\\') return false;
    const wchar_t *c = p + 3;
    while (*c) {
        const wchar_t *e = c;
        while (*e && *e != L'\\' && *e != L'/') ++e;
        if (pv_trash_odd_name(c, (size_t)(e - c))) return false;
        c = *e ? e + 1 : e;
    }
    return true;
}

/* One plain path, alone. */
static proven_sys_fs_open_result_t pv_trash_one(const wchar_t *plain) {
    proven_sys_fs_open_result_t r = PROVEN_SYS_FS_OPEN_ERROR;
    const wchar_t *one[1] = { plain };
    pv_trash_job_t job = { .paths = one, .n = 1, .res = &r };
    pv_trash_run(&job);
    return r;
}

/*
 * A path the shell cannot take as it is (past MAX_PATH, a name ending in a dot or a space, a
 * device's name), on a fixed drive (D-106 T3-a, after rubraview RV-329):
 *   (1) its 8.3 form, when Windows keeps one that the shell takes;
 *   (2) else one rename, on its own volume, to the nearest folder above it the shell takes, under a
 *       short safe name (" (2)".." (99)" on a clash), and the bin from there - which then names that
 *       folder as where it was. A rename, never a copy; never deleted instead. When the bin does not
 *       take it, it is renamed back; when that fails, `left_at` names where it is now (ERROR).
 * `lit` is "\\?\X:\...". Without `allow_rename` only (1): UNSUPPORTED when there is no such 8.3 form.
 */
static proven_sys_fs_open_result_t pv_trash_literal(const wchar_t *lit, bool allow_rename, char *left_at, size_t left_cap) {
    const size_t ln = wcslen(lit);
    wchar_t *buf = HeapAlloc(GetProcessHeap(), 0, (ln + 8) * sizeof(wchar_t));
    if (!buf) return PROVEN_SYS_FS_OPEN_ERROR;
    const DWORD k = GetShortPathNameW(lit, buf, (DWORD)(ln + 8));
    if (k > 0 && k < ln + 8) {
        const wchar_t *s = wcsncmp(buf, L"\\\\?\\", 4) == 0 ? buf + 4 : buf;
        if (pv_trash_plain_ok(s)) {
            const proven_sys_fs_open_result_t r = pv_trash_one(s);
            HeapFree(GetProcessHeap(), 0, buf);
            return r;
        }
    }
    HeapFree(GetProcessHeap(), 0, buf);
    if (!allow_rename) return PROVEN_SYS_FS_OPEN_UNSUPPORTED;

    const wchar_t *plain = lit + 4;
    const size_t n = ln - 4;
    size_t ls = n;
    while (ls > 3 && plain[ls - 1] != L'\\') --ls;
    if (n <= 3) return PROVEN_SYS_FS_OPEN_UNSUPPORTED;   /* a drive's root */
    /* the name: at most 100 units, never half a pair, no trailing dot or space; "_" before an odd one */
    wchar_t name[112];
    size_t nl = n - ls < 100 ? n - ls : 100;
    if (nl < n - ls && IS_LOW_SURROGATE(plain[ls + nl])) --nl;
    size_t o = 1;
    for (size_t i = 0; i < nl; ++i) name[o++] = plain[ls + i];
    while (o > 1 && (name[o - 1] == L'.' || name[o - 1] == L' ')) --o;
    size_t from = 1;
    if (o == 1 || pv_trash_odd_name(name + 1, o - 1)) { name[0] = L'_'; from = 0; }
    const wchar_t *nm = name + from;
    const size_t nml = o - from;
    /* the nearest folder above it the shell takes, with room for the name and " (99)" */
    size_t at = ls - 1;   /* the separator before the name */
    wchar_t *staged = HeapAlloc(GetProcessHeap(), 0, (MAX_PATH + 8) * sizeof(wchar_t));
    if (!staged) return PROVEN_SYS_FS_OPEN_ERROR;
    for (;;) {
        const size_t dl = at <= 2 ? 3 : at;
        bool fits = dl + 1 + nml + 5 < MAX_PATH;
        if (fits) {
            wmemcpy(staged, plain, dl);
            staged[dl] = 0;
            fits = dl == 3 || pv_trash_plain_ok(staged);
        }
        if (fits) break;
        if (at <= 2) { HeapFree(GetProcessHeap(), 0, staged); return PROVEN_SYS_FS_OPEN_UNSUPPORTED; }
        do --at; while (at > 2 && plain[at] != L'\\');
    }
    const size_t dl = at <= 2 ? 3 : at;
    proven_sys_fs_open_result_t r = PROVEN_SYS_FS_OPEN_UNSUPPORTED;
    bool moved = false;
    for (int i = 1; i < 100 && !moved; ++i) {
        size_t p = dl;
        if (staged[p - 1] != L'\\') staged[p++] = L'\\';
        wmemcpy(staged + p, nm, nml);
        p += nml;
        if (i > 1) {
            staged[p++] = L' ';
            staged[p++] = L'(';
            if (i >= 10) staged[p++] = (wchar_t)(L'0' + i / 10);
            staged[p++] = (wchar_t)(L'0' + i % 10);
            staged[p++] = L')';
        }
        staged[p] = 0;
        if (MoveFileExW(lit, staged, 0)) { moved = true; break; }   /* one volume: a rename */
        const DWORD e = GetLastError();
        if (e != ERROR_ALREADY_EXISTS && e != ERROR_FILE_EXISTS) { r = path_refusal(e); break; }
    }
    if (moved) {
        r = pv_trash_one(staged);
        if (r != PROVEN_SYS_FS_OPEN_OK && GetFileAttributesW(staged) != INVALID_FILE_ATTRIBUTES && !MoveFileExW(staged, lit, 0)) {
            if (left_at && left_cap) {
                size_t w = win_wide_to_utf8_out(staged, (int)wcslen(staged), left_at, left_cap - 1, NULL);
                left_at[w < left_cap ? w : 0] = 0;
            }
            r = PROVEN_SYS_FS_OPEN_ERROR;   /* neither in the bin nor where it was */
        }
    }
    HeapFree(GetProcessHeap(), 0, staged);
    return r;
}

/* `path` as the bin wants it: its wide form, the plain drive path in it, and the literal one. */
typedef struct { wchar_t *w; const wchar_t *plain; wchar_t *lit; } pv_trash_path_t;

static void pv_trash_path_free(pv_trash_path_t *p) {
    if (p->w) HeapFree(GetProcessHeap(), 0, p->w);
    if (p->lit) HeapFree(GetProcessHeap(), 0, p->lit);
    *p = (pv_trash_path_t){0};
}

/* OK, with `out` filled, for an item that exists on a fixed drive; UNSUPPORTED for a share, another
 * kind of drive, or a stream; the item's own refusal otherwise. */
static proven_sys_fs_open_result_t pv_trash_path(const char *path, pv_trash_path_t *out) {
    *out = (pv_trash_path_t){0};
    out->w = utf8_to_wide_alloc(path);
    if (!out->w) return PROVEN_SYS_FS_OPEN_ERROR;
    wchar_t root[4];
    out->plain = pv_trash_plain(out->w, root);
    if (!out->plain || GetDriveTypeW(root) != DRIVE_FIXED || wcschr(out->plain + 2, L':')) {
        pv_trash_path_free(out);
        return PROVEN_SYS_FS_OPEN_UNSUPPORTED;
    }
    const size_t n = wcslen(out->plain);
    out->lit = HeapAlloc(GetProcessHeap(), 0, (n + 5) * sizeof(wchar_t));
    if (!out->lit) { pv_trash_path_free(out); return PROVEN_SYS_FS_OPEN_ERROR; }
    wmemcpy(out->lit, L"\\\\?\\", 4);
    for (size_t i = 0; i <= n; ++i) out->lit[4 + i] = out->plain[i] == L'/' ? L'\\' : out->plain[i];
    if (GetFileAttributesW(out->lit) == INVALID_FILE_ATTRIBUTES) {
        const DWORD e = GetLastError();
        pv_trash_path_free(out);
        return path_refusal(e);
    }
    return PROVEN_SYS_FS_OPEN_OK;
}

proven_sys_fs_open_result_t proven_sys_fs_trash_path(const char *path, bool allow_rename, char *left_at, size_t left_cap) {
    if (left_at && left_cap) left_at[0] = 0;
    if (!path) return PROVEN_SYS_FS_OPEN_ERROR;
    if (!pv_com_ready()) return PROVEN_SYS_FS_OPEN_UNSUPPORTED;
    pv_trash_path_t p;
    proven_sys_fs_open_result_t r = pv_trash_path(path, &p);
    if (r != PROVEN_SYS_FS_OPEN_OK) return r;
    r = pv_trash_plain_ok(p.plain) ? pv_trash_one(p.plain) : pv_trash_literal(p.lit, allow_rename, left_at, left_cap);
    pv_trash_path_free(&p);
    return r;
}

void proven_sys_fs_trash_paths(const char *const *paths, size_t n, proven_sys_fs_open_result_t *res,
                               bool *literal) {
    if (!paths || !res || !literal) return;
    for (size_t i = 0; i < n; ++i) { res[i] = PROVEN_SYS_FS_OPEN_ERROR; literal[i] = false; }
    if (n == 0) return;
    if (!pv_com_ready()) {
        for (size_t i = 0; i < n; ++i) res[i] = PROVEN_SYS_FS_OPEN_UNSUPPORTED;
        return;
    }
    pv_trash_path_t *ps = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n * sizeof *ps);
    const wchar_t **plain = HeapAlloc(GetProcessHeap(), 0, n * sizeof *plain);
    size_t *at = HeapAlloc(GetProcessHeap(), 0, n * sizeof *at);
    proven_sys_fs_open_result_t *got = HeapAlloc(GetProcessHeap(), 0, n * sizeof *got);
    if (ps && plain && at && got) {
        size_t k = 0;
        for (size_t i = 0; i < n; ++i) {
            res[i] = pv_trash_path(paths[i], &ps[i]);
            if (res[i] != PROVEN_SYS_FS_OPEN_OK) continue;
            if (pv_trash_plain_ok(ps[i].plain)) { plain[k] = ps[i].plain; at[k++] = i; }
            else literal[i] = true;   /* the caller sends it alone, and hears where it is left */
        }
        pv_trash_job_t job = { .paths = plain, .n = k, .res = got };
        if (k > 0) pv_trash_run(&job);
        for (size_t j = 0; j < k; ++j) res[at[j]] = got[j];
    }
    if (ps) for (size_t i = 0; i < n; ++i) pv_trash_path_free(&ps[i]);
    if (got) HeapFree(GetProcessHeap(), 0, got);
    if (at) HeapFree(GetProcessHeap(), 0, at);
    if (plain) HeapFree(GetProcessHeap(), 0, (void *)plain);
    if (ps) HeapFree(GetProcessHeap(), 0, ps);
}

bool proven_sys_fs_local_time_text(char out[20]) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    if (t.wYear > 9999u) return false;
    /* By hand: wsprintfA would make every proven_fs user import user32. */
    const unsigned v[6] = { t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond };
    static const char sep[6] = { 0, '-', '-', 'T', ':', ':' };
    int k = 0;
    for (int i = 0; i < 6; ++i) {
        if (sep[i]) out[k++] = sep[i];
        if (i == 0) { out[k++] = (char)('0' + v[0] / 1000u); out[k++] = (char)('0' + v[0] / 100u % 10u); }
        out[k++] = (char)('0' + v[i] / 10u % 10u);
        out[k++] = (char)('0' + v[i] % 10u);
    }
    out[k] = '\0';
    return k == 19;
}

bool proven_sys_fs_user_id(unsigned long long *out) {
    if (out) *out = 0;
    return false;
}

bool proven_sys_fs_dirh_writable(proven_sys_dirh_t dir) {
    (void)dir;
    return false;
}

proven_sys_fs_open_result_t proven_sys_fs_link_at(proven_sys_dirh_t from, const char *from_name,
                                                  proven_sys_dirh_t to, const char *to_name) {
    (void)from; (void)from_name; (void)to; (void)to_name;
    return PROVEN_SYS_FS_OPEN_UNSUPPORTED;   /* fs_ops uses ReplaceFileW here */
}

#else
/* A translation unit must not be empty. */
typedef int proven_sys_fs_win_unused_t;
#endif
