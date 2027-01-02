/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_FS_SCOPE_H
#define PROVEN_FS_SCOPE_H

/**
 * @file fs_scope.h
 * @brief Object identity, alias-safe canonical paths, scoped handle confinement,
 *        declarative path policies, and multi-root sandboxes (RFC-0078 phase 2).
 *
 * Hosted only (excluded when PROVEN_FREESTANDING is defined).
 */

#include "proven/fs.h"
#include "proven/path.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Canonical physical object identity.
 *
 * On POSIX, `(volume_id, file_id_lo)` holds `(st_dev, st_ino)` with `file_id_hi == 0`.
 * On Windows, prefers 128-bit NTFS/ReFS `FileIdInfo` (`file_id_lo`, `file_id_hi`) and falls
 * back to 64-bit `BY_HANDLE_FILE_INFORMATION` indices. `reliable` is false on filesystems
 * without persistent object IDs (such as FAT/exFAT or volatile synthetic filesystems).
 */
typedef struct {
    proven_u64 volume_id;
    proven_u64 file_id_lo;
    proven_u64 file_id_hi;
    proven_u64 nlink;
    bool       reliable;
} proven_fs_obj_id_t;

/** @brief Query canonical object identity for an open file handle. */
[[nodiscard]]
proven_err_t proven_fs_obj_id_file(proven_file_t file, proven_fs_obj_id_t *out);

/** @brief Query canonical object identity for an open directory handle. */
[[nodiscard]]
proven_err_t proven_fs_obj_id_dirh(proven_fs_dirh_t dir, proven_fs_obj_id_t *out);

/** @brief Query canonical object identity at `path` (follows symlinks if present). */
[[nodiscard]]
proven_err_t proven_fs_obj_id_path(proven_allocator_t scratch, proven_u8str_view_t path, proven_fs_obj_id_t *out);

/** @brief True if both identities are reliable and match identically (ignores `nlink`). */
[[nodiscard]]
bool proven_fs_obj_id_eq(proven_fs_obj_id_t a, proven_fs_obj_id_t b);

/**
 * @brief True into `*out` if open handles `a` and `b` refer to the same physical object.
 *
 * Compares reliable 128-bit/64-bit object IDs directly, and falls back to normalized
 * on-disk final names via `scratch` when either filesystem marks `reliable == false`.
 */
[[nodiscard]]
proven_err_t proven_fs_same_object(proven_allocator_t scratch, proven_file_t a, proven_file_t b, bool *out);

/** @brief Convenience path form of proven_fs_same_object. */
[[nodiscard]]
proven_err_t proven_fs_same_path_object(proven_allocator_t scratch, proven_u8str_view_t a,
                                        proven_u8str_view_t b, bool *out);

/**
 * @brief The canonical on-disk absolute path of an open directory handle `dir`.
 *        Uses `alloc` for the returned UTF-8 string.
 */
[[nodiscard]]
proven_result_u8str_t proven_fs_dirh_final_name(proven_allocator_t alloc, proven_fs_dirh_t dir);

struct proven_fs_scope_s;

/**
 * @brief Resolve the canonical on-disk path of `path`.
 *
 * If `scope_or_null` is non-NULL, `path` is treated as relative to that scope and confined
 * under its handle and policy rules before returning its normalized on-disk final path.
 * If `scope_or_null` is NULL, opens `path` cleanly and queries its on-disk final name.
 */
[[nodiscard]]
proven_result_u8str_t proven_fs_canonical(proven_allocator_t alloc, const struct proven_fs_scope_s *scope_or_null,
                                          proven_u8str_view_t path);

/** @brief Capability flags allowed through a `proven_fs_scope_t`. */
typedef enum {
    PROVEN_FS_ALLOW_READ     = 1u << 0,
    PROVEN_FS_ALLOW_WRITE    = 1u << 1,
    PROVEN_FS_ALLOW_CREATE   = 1u << 2,
    PROVEN_FS_ALLOW_DELETE   = 1u << 3,
    PROVEN_FS_ALLOW_RENAME   = 1u << 4,
    PROVEN_FS_ALLOW_CHMOD    = 1u << 5,
    PROVEN_FS_ALLOW_TRAVERSE = 1u << 6,
    PROVEN_FS_ALLOW_ALL      = 0x7Fu
} proven_fs_cap_t;

/** @brief Path-aliasing and component security rules enforced by `proven_fs_scope_t`. */
typedef enum {
    PROVEN_FS_RULE_NONE                   = 0u,
    PROVEN_FS_RULE_NO_SYMLINKS            = 1u << 0,
    PROVEN_FS_RULE_NO_REPARSE_ALL         = 1u << 1,
    PROVEN_FS_RULE_NO_CROSS_MOUNT         = 1u << 2,
    PROVEN_FS_RULE_NO_PARENT_DOTDOT       = 1u << 3,
    PROVEN_FS_RULE_NO_HARDLINKED_FILES    = 1u << 4,
    PROVEN_FS_RULE_NO_ADS                 = 1u << 5,
    PROVEN_FS_RULE_NO_SHORT_8_3           = 1u << 6,
    PROVEN_FS_RULE_NO_TRAILING_DOT_SP     = 1u << 7,
    PROVEN_FS_RULE_NO_RESERVED_DOS        = 1u << 8,
    PROVEN_FS_RULE_NO_UNC_REMOTE          = 1u << 9,
    PROVEN_FS_RULE_NO_DEVICE_NAMESPACE    = 1u << 10,
    PROVEN_FS_RULE_REQUIRE_OWNER_ONLY     = 1u << 11,
    PROVEN_FS_RULE_EXACT_CASE             = 1u << 12,
    PROVEN_FS_RULE_ALLOW_NON_LINK_REPARSE = 1u << 13
} proven_fs_rule_flags_t;

/** @brief Immutable capability + security-rule policy attached to a scope. */
typedef struct {
    proven_u32 allow_caps;
    proven_u32 rules;
} proven_fs_policy_t;

/** @brief Structured refusal category for audit logging. */
typedef enum {
    PROVEN_FS_DENY_NONE = 0,
    PROVEN_FS_DENY_CAPABILITY,
    PROVEN_FS_DENY_SYMLINK_OR_REPARSE,
    PROVEN_FS_DENY_CROSS_MOUNT,
    PROVEN_FS_DENY_ESCAPE_OR_DOTDOT,
    PROVEN_FS_DENY_MULTI_HARDLINK,
    PROVEN_FS_DENY_ADS,
    PROVEN_FS_DENY_SHORT_8_3_OR_CASE,
    PROVEN_FS_DENY_TRAILING_DOT_SPACE,
    PROVEN_FS_DENY_RESERVED_DOS,
    PROVEN_FS_DENY_UNC_OR_REMOTE,
    PROVEN_FS_DENY_DEVICE_NAMESPACE,
    PROVEN_FS_DENY_NOT_OWNER_ONLY,
    PROVEN_FS_DENY_DENY_LIST,
    PROVEN_FS_DENY_OUTSIDE_SANDBOX
} proven_fs_deny_kind_t;

/** @brief Refusal diagnostic emitted optionally by scoped and sandbox calls. */
typedef struct {
    proven_fs_deny_kind_t kind;
    proven_err_t          err;
} proven_fs_deny_reason_t;

/** @brief Root-handle capability scope confining all operations below `root`. */
typedef struct proven_fs_scope_s {
    proven_fs_dirh_t   root;
    proven_fs_policy_t policy;
    proven_fs_obj_id_t root_id;
} proven_fs_scope_t;

/** @brief Result wrapper for opening a scoped directory capability. */
typedef struct {
    proven_err_t      err;
    proven_fs_scope_t value;
} proven_result_scope_t;

/** @brief Strict default policy enabling every anti-aliasing rule and `allow_caps`. */
[[nodiscard]]
proven_fs_policy_t proven_fs_policy_strict(proven_u32 allow_caps);

/** @brief Open a scoped directory capability anchored at `root_path` (follows links in `root_path` at setup). */
[[nodiscard]]
proven_result_scope_t proven_fs_scope_open(proven_allocator_t scratch, proven_u8str_view_t root_path,
                                           proven_fs_policy_t policy);

/**
 * @brief Wrap an existing directory handle `root` as a scope (duplicates the handle so the
 *        caller keeps ownership of `root` and closes the scope separately).
 */
[[nodiscard]]
proven_result_scope_t proven_fs_scope_from_dirh(proven_fs_dirh_t root, proven_fs_policy_t policy);

/** @brief Release the root handle held by `scope` and zero the struct. */
void proven_fs_scope_close(proven_fs_scope_t *scope);

/** @brief Return the anchored root object identity recorded when `scope` opened. */
[[nodiscard]]
proven_fs_obj_id_t proven_fs_scope_root_id(const proven_fs_scope_t *scope);

/** @brief Return the policy configured on `scope`. */
[[nodiscard]]
proven_fs_policy_t proven_fs_scope_policy(const proven_fs_scope_t *scope);

/**
 * @brief Open or create a file at `rel_path` confined under `scope`.
 *
 * TRUNC takes effect after every check: a refused open leaves the file's bytes. Under
 * PROVEN_FS_RULE_REQUIRE_OWNER_ONLY a file this call creates is owner-only from the start.
 */
[[nodiscard]]
proven_result_file_t proven_fs_scope_open_file(const proven_fs_scope_t *scope, proven_u8str_view_t rel_path,
                                               int mode, proven_fs_deny_reason_t *deny);

/** @brief Open a subdirectory handle at `rel_path` confined under `scope`. */
[[nodiscard]]
proven_result_dirh_t proven_fs_scope_open_dir(const proven_fs_scope_t *scope, proven_u8str_view_t rel_path,
                                              proven_fs_deny_reason_t *deny);

/** @brief Stat `rel_path` under `scope` without following symlinks at intermediate or leaf steps. */
[[nodiscard]]
proven_err_t proven_fs_scope_stat(const proven_fs_scope_t *scope, proven_u8str_view_t rel_path,
                                  proven_fs_stat_t *out, proven_fs_deny_reason_t *deny);

/** @brief Create directory (or parents when `recursive` is true) at `rel_path` under `scope`. */
[[nodiscard]]
proven_err_t proven_fs_scope_mkdir(const proven_fs_scope_t *scope, proven_u8str_view_t rel_path,
                                   bool recursive, proven_fs_deny_reason_t *deny);

/** @brief Remove file or empty directory `kind` at `rel_path` under `scope`. */
[[nodiscard]]
proven_err_t proven_fs_scope_remove(const proven_fs_scope_t *scope, proven_u8str_view_t rel_path,
                                    proven_fs_type_t kind, proven_fs_deny_reason_t *deny);

/** @brief Rename `from_rel` to `to_rel` within `scope`. */
[[nodiscard]]
proven_err_t proven_fs_scope_rename(const proven_fs_scope_t *scope, proven_u8str_view_t from_rel,
                                    proven_u8str_view_t to_rel, bool replace,
                                    proven_fs_deny_reason_t *deny);

/** @brief Change permissions on `rel_path` within `scope` (never follows links). */
[[nodiscard]]
proven_err_t proven_fs_scope_chmod(const proven_fs_scope_t *scope, proven_u8str_view_t rel_path,
                                   proven_fs_perms_t perms, proven_fs_deny_reason_t *deny);

/** @brief Multi-root allow/deny path sandbox holding opened scopes and canonical deny targets. */
typedef struct {
    proven_allocator_t alloc;
    void              *internal;
} proven_fs_sandbox_t;

/** @brief Initialize `sb` using `alloc`. */
[[nodiscard]]
proven_err_t proven_fs_sandbox_init(proven_fs_sandbox_t *sb, proven_allocator_t alloc);

/** @brief Close every held scope and release all memory owned by `sb`. */
void proven_fs_sandbox_destroy(proven_fs_sandbox_t *sb);

/** @brief Add an allowed root directory `root_path` governed by `policy` into `sb`. */
[[nodiscard]]
proven_err_t proven_fs_sandbox_allow(proven_fs_sandbox_t *sb, proven_u8str_view_t root_path,
                                     proven_fs_policy_t policy);

/**
 * @brief Register a denied path or subtree inside `sb`.
 *
 * Stores both the canonical path prefix and (when present on disk) the physical object ID
 * so symlinks, junctions, hard links, 8.3 short names, and case variants are blocked.
 * A path that is not there yet is resolved as a candidate is - its deepest existing directory
 * followed, a relative one from the current directory of this call - so the rule holds once it is made.
 */
[[nodiscard]]
proven_err_t proven_fs_sandbox_deny(proven_fs_sandbox_t *sb, proven_u8str_view_t deny_path);

/**
 * @brief Resolve `candidate_path` to an allowed scope index (`*out_scope_index`) and normalized
 *        relative path (`*out_rel_path`, owned in `sb->alloc`) while enforcing every deny entry
 *        and scope policy along the descent.
 */
[[nodiscard]]
proven_err_t proven_fs_sandbox_resolve(const proven_fs_sandbox_t *sb, proven_u8str_view_t candidate_path,
                                       proven_size_t *out_scope_index, proven_u8str_t *out_rel_path,
                                       proven_fs_deny_reason_t *deny);

/** @brief Return read-only pointer to the allowed scope at `index`, or NULL if out of bounds. */
[[nodiscard]]
const proven_fs_scope_t *proven_fs_sandbox_scope(const proven_fs_sandbox_t *sb, proven_size_t index);

#ifdef __cplusplus
}
#endif

#endif /* PROVEN_FS_SCOPE_H */
