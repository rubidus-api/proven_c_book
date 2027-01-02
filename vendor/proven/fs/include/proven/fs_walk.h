/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_FS_WALK_H
#define PROVEN_FS_WALK_H

/**
 * @file fs_walk.h
 * @brief OS filesystem discovery, single-pass bulk directory listings, arena/slab
 *        collections, index sorting/filtering, scoped recursive walking, and
 *        usage measurement (RFC-0078 phase 3).
 *
 * Hosted only (excluded when PROVEN_FREESTANDING is defined).
 */

#include "proven/fs_scope.h"
#include "proven/arena.h"

#ifdef __cplusplus
extern "C" {
#endif

/* --- 1. OS Roots, Known Directories, Remote Detection & Absolute Paths ---- */

/** @brief Classification of an OS filesystem root / drive / mount point. */
typedef enum {
    PROVEN_FS_ROOT_UNKNOWN = 0,
    PROVEN_FS_ROOT_FIXED,
    PROVEN_FS_ROOT_REMOVABLE,
    PROVEN_FS_ROOT_REMOTE,
    PROVEN_FS_ROOT_OPTICAL,
    PROVEN_FS_ROOT_RAM,
    PROVEN_FS_ROOT_POSIX_MOUNT
} proven_fs_root_kind_t;

/** @brief One OS root entry returned by `proven_fs_roots`. */
typedef struct {
    proven_u8str_view_t   path;
    proven_u8str_view_t   label;
    proven_fs_root_kind_t kind;
    bool                  writable;
} proven_fs_root_t;

/** @brief Owned collection of OS root entries. Destroy with `proven_fs_roots_destroy`. */
typedef struct {
    proven_fs_root_t *items;
    proven_size_t     count;
    void             *internal;
} proven_fs_root_list_t;

/**
 * @brief Enumerate OS roots / drives / non-virtual mount points without blocking on offline
 *        removable media or disconnected network shares.
 */
[[nodiscard]]
proven_err_t proven_fs_roots(proven_allocator_t alloc, proven_fs_root_list_t *out);

/** @brief Release memory owned by `*list` and zero it. */
void proven_fs_roots_destroy(proven_allocator_t alloc, proven_fs_root_list_t *list);

/** @brief Standard user and system directory categories. */
typedef enum {
    PROVEN_FS_KNOWN_HOME = 0,
    PROVEN_FS_KNOWN_DESKTOP,
    PROVEN_FS_KNOWN_DOCUMENTS,
    PROVEN_FS_KNOWN_DOWNLOADS,
    PROVEN_FS_KNOWN_PICTURES,
    PROVEN_FS_KNOWN_VIDEOS,
    PROVEN_FS_KNOWN_MUSIC,
    PROVEN_FS_KNOWN_CONFIG,
    PROVEN_FS_KNOWN_DATA,
    PROVEN_FS_KNOWN_CACHE,
    PROVEN_FS_KNOWN_TEMP
} proven_fs_known_dir_kind_t;

/** @brief Resolve a standard directory path into a newly allocated UTF-8 string in `alloc`. */
[[nodiscard]]
proven_result_u8str_t proven_fs_known_dir(proven_allocator_t alloc, proven_fs_known_dir_kind_t kind);

/**
 * @brief Non-blocking predicate: sets `*out_remote` to true if `path` resides on a remote
 *        filesystem or UNC share according to local OS drive/mount tables. Never sends network I/O.
 */
[[nodiscard]]
proven_err_t proven_fs_is_remote(proven_allocator_t scratch, proven_u8str_view_t path, bool *out_remote);

/**
 * @brief Resolve `path` to a lexically normalized absolute path against the current working
 *        directory without requiring the target path to exist on disk.
 */
[[nodiscard]]
proven_result_u8str_t proven_fs_absolute(proven_allocator_t alloc, proven_u8str_view_t path);

/* --- 2. Single-Pass Bulk Listings & Index Sort / Filter ------------------- */

/** @brief Opt-in metadata flags for bulk directory listings and tree walks. */
typedef enum {
    PROVEN_FS_DIR_OPT_NONE    = 0u,
    PROVEN_FS_DIR_OPT_TIMES   = 1u << 0,
    PROVEN_FS_DIR_OPT_SIZE    = 1u << 1,
    PROVEN_FS_DIR_OPT_ATTRS   = 1u << 2,
    PROVEN_FS_DIR_OPT_OBJ_ID  = 1u << 3,
    PROVEN_FS_DIR_OPT_FOLLOW  = 1u << 4,
    PROVEN_FS_DIR_OPT_ON_DISK = 1u << 5,
    PROVEN_FS_DIR_OPT_ALL     = 0x3Fu,     /**< every optional field; not the behavior below */
    PROVEN_FS_DIR_OPT_SKIP_BAD_NAMES = 1u << 6 /**< proven_fs_listing_read and its forms: leave out an entry whose
                                                    name is not text and count it in `bad_names`, where the call is
                                                    PROVEN_ERR_INVALID_ENCODING without it (since v0.149.0) */
} proven_fs_dir_flags_t;

/** @brief Bitmask indicating which optional fields in `proven_fs_item_t` are populated. */
typedef enum {
    PROVEN_FS_ITEM_HAS_TIMES    = 1u << 0,
    PROVEN_FS_ITEM_HAS_SIZE     = 1u << 1,
    PROVEN_FS_ITEM_HAS_ATTRS    = 1u << 2,
    PROVEN_FS_ITEM_HAS_OBJ_ID   = 1u << 3,
    PROVEN_FS_ITEM_HAS_ON_DISK  = 1u << 4,
    PROVEN_FS_ITEM_HAS_REL_PATH = 1u << 5
} proven_fs_item_present_t;

/** @brief Rich single-pass entry stored in `proven_fs_listing_t` or yielded by `proven_fs_tree_walk_next`. */
typedef struct {
    proven_u8str_view_t name;
    proven_u8str_view_t rel_path;
    proven_fs_type_t    type;
    proven_u32          present;
    proven_u32          attrs;
    proven_u32          attrs_supported;
    proven_u64          size;
    proven_u64          on_disk_bytes;
    proven_i64          mtime;
    proven_i64          ctime;
    proven_i64          atime;
    proven_u32          mtime_ns;
    proven_u32          ctime_ns;
    proven_u32          atime_ns;
    proven_fs_obj_id_t  id;
    proven_size_t       depth;
    bool                is_symlink;
} proven_fs_item_t;

/** @brief Flat slab- or arena-backed directory listing with zero per-entry heap allocations. */
typedef struct {
    proven_fs_item_t *items;
    proven_size_t     count;
    proven_size_t     cap;
    void             *internal;
    bool              arena_backed;
    proven_size_t     bad_names;    /**< entries left out by PROVEN_FS_DIR_OPT_SKIP_BAD_NAMES (since v0.149.0) */
} proven_fs_listing_t;

/** @brief Read one directory into a slab-backed `proven_fs_listing_t` in a single pass. */
[[nodiscard]]
proven_err_t proven_fs_listing_read(proven_allocator_t alloc, proven_u8str_view_t dir_path,
                                    proven_u32 dir_flags, proven_fs_listing_t *out);

/** @brief Read an already open directory handle `dir` into a slab-backed `proven_fs_listing_t`. */
[[nodiscard]]
proven_err_t proven_fs_listing_read_dirh(proven_allocator_t alloc, proven_fs_dirh_t dir,
                                         proven_u32 dir_flags, proven_fs_listing_t *out);

/**
 * @brief Read `rel_dir` confined under `scope` into a slab-backed `proven_fs_listing_t`.
 *        Passing empty or "." lists `scope->root` directly.
 */
[[nodiscard]]
proven_err_t proven_fs_listing_read_scoped(proven_allocator_t alloc, const proven_fs_scope_t *scope,
                                           proven_u8str_view_t rel_dir, proven_u32 dir_flags,
                                           proven_fs_listing_t *out, proven_fs_deny_reason_t *deny);

/**
 * @brief Read one directory directly into `arena` (`arena_backed = true`). Calling
 *        `proven_arena_reset(arena)` frees all items and string storage in O(1).
 */
[[nodiscard]]
proven_err_t proven_fs_listing_read_arena(proven_arena_t *arena, proven_u8str_view_t dir_path,
                                          proven_u32 dir_flags, proven_fs_listing_t *out);

/** @brief Free memory owned by `*listing` (no-op on backing storage when `arena_backed` is true). */
void proven_fs_listing_destroy(proven_allocator_t alloc, proven_fs_listing_t *listing);

/** @brief Sort key for index permutation sorting via `proven_fs_listing_sort_indices`. */
typedef enum {
    PROVEN_FS_SORT_NAME = 0,
    PROVEN_FS_SORT_NAME_CI,
    PROVEN_FS_SORT_SIZE,
    PROVEN_FS_SORT_MTIME,
    PROVEN_FS_SORT_CTIME,
    PROVEN_FS_SORT_EXT,
    PROVEN_FS_SORT_TYPE
} proven_fs_sort_key_t;

/** @brief Sort options for `proven_fs_listing_sort_indices`. */
typedef struct {
    proven_fs_sort_key_t key;
    bool                 descending;
    bool                 folders_first;
} proven_fs_sort_opts_t;

/**
 * @brief Populate `order[0 .. listing->count - 1]` with item indices and sort them in O(n log n)
 *        without copying `proven_fs_item_t` structs.
 */
[[nodiscard]]
proven_err_t proven_fs_listing_sort_indices(const proven_fs_listing_t *listing, proven_fs_sort_opts_t opts,
                                            proven_size_t *order, proven_size_t order_cap,
                                            proven_size_t *out_count);

/** @brief Predicate callback for filtering listing indices. */
typedef bool (*proven_fs_item_filter_fn)(void *ctx, const proven_fs_item_t *item);

/**
 * @brief Fill `order` with indices of items matching `pred(ctx, &listing->items[i])`.
 *        A NULL `pred` matches every item.
 */
[[nodiscard]]
proven_err_t proven_fs_listing_filter_indices(const proven_fs_listing_t *listing,
                                              proven_fs_item_filter_fn pred, void *ctx,
                                              proven_size_t *order, proven_size_t order_cap,
                                              proven_size_t *out_count);

/* --- 3. Scoped Handle-Anchored Recursive Tree Walker ---------------------- */

/** @brief Configuration options for `proven_fs_tree_walk_open_scoped`. */
typedef struct {
    proven_size_t        max_depth;
    proven_u32           dir_flags;
    bool                 stay_on_device;
    bool                 follow_symlinks;
    proven_u64           budget_ms;
    const volatile bool *cancel;
} proven_fs_tree_walk_opts_t;

/** @brief Streaming handle-anchored recursive walker bounded to O(depth) memory. */
typedef struct {
    void *internal;
} proven_fs_tree_walk_t;

/** @brief Result wrapper for opening a scoped tree walker. */
typedef struct {
    proven_err_t          err;
    proven_fs_tree_walk_t value;
} proven_result_tree_walk_t;

/** @brief Return sensible default options for scoped tree walking. */
[[nodiscard]]
proven_fs_tree_walk_opts_t proven_fs_tree_walk_opts_default(void);

/**
 * @brief Open a handle-anchored pre-order walk at `rel_root` confined within `scope`.
 *        Enforces `scope->policy`, tracks ancestor object IDs against cycles, and never leaks
 *        above the root handle.
 */
[[nodiscard]]
proven_result_tree_walk_t proven_fs_tree_walk_open_scoped(proven_allocator_t alloc,
                                                          const proven_fs_scope_t *scope,
                                                          proven_u8str_view_t rel_root,
                                                          const proven_fs_tree_walk_opts_t *opts,
                                                          proven_fs_deny_reason_t *deny);

/**
 * @brief Advance the walk by one entry in pre-order. Returns PROVEN_ERR_EOF on completion,
 *        PROVEN_ERR_TIMEOUT if `budget_ms` expires, PROVEN_ERR_CANCELLED if `*cancel` becomes true,
 *        or a directory-specific error with `out_item` naming that directory while keeping the
 *        walker positioned to continue with siblings on subsequent calls.
 */
[[nodiscard]]
proven_err_t proven_fs_tree_walk_next(proven_fs_tree_walk_t *walk, proven_fs_item_t *out_item);

/** @brief Skip descending into the directory just returned by `proven_fs_tree_walk_next`. */
void proven_fs_tree_walk_skip_subtree(proven_fs_tree_walk_t *walk);

/** @brief Close all open directory handles and free walker state. */
void proven_fs_tree_walk_close(proven_fs_tree_walk_t *walk);

/* --- 4. Subtree Usage & Space Measurement --------------------------------- */

/** @brief Behavior flags for `proven_fs_measure_usage` and `_scoped`. */
typedef enum {
    PROVEN_FS_USAGE_NONE                 = 0u,
    PROVEN_FS_USAGE_STAY_ON_DEVICE       = 1u << 0,
    PROVEN_FS_USAGE_COUNT_HARDLINKS_ONCE = 1u << 1
} proven_fs_usage_flags_t;

/** @brief Options controlling subtree size/count aggregation. */
typedef struct {
    proven_size_t        max_depth;
    proven_u64           budget_ms;
    proven_u32           flags;
    const volatile bool *cancel;
} proven_fs_usage_opts_t;

/** @brief Usage summary produced by `proven_fs_measure_usage` and `_scoped`. */
typedef struct {
    proven_u64 file_count;
    proven_u64 dir_count;
    proven_u64 link_count;
    proven_u64 logical_bytes;
    proven_u64 on_disk_bytes;
    proven_u64 error_count;
    bool       timed_out;
    bool       canceled;
} proven_fs_usage_t;

/** @brief Return default usage measurement options (`COUNT_HARDLINKS_ONCE`, unlimited depth). */
[[nodiscard]]
proven_fs_usage_opts_t proven_fs_usage_opts_default(void);

/**
 * @brief Measure file/directory counts, logical bytes, and cluster/block on-disk bytes under
 *        `path`. Timeouts and cancellations leave partial totals in `*out` and return PROVEN_OK
 *        with `timed_out` or `canceled` set.
 */
[[nodiscard]]
proven_err_t proven_fs_measure_usage(proven_allocator_t scratch, proven_u8str_view_t path,
                                     const proven_fs_usage_opts_t *opts, proven_fs_usage_t *out);

/** @brief Scoped variant of `proven_fs_measure_usage` anchored within `scope`. */
[[nodiscard]]
proven_err_t proven_fs_measure_usage_scoped(proven_allocator_t scratch, const proven_fs_scope_t *scope,
                                            proven_u8str_view_t rel_path,
                                            const proven_fs_usage_opts_t *opts,
                                            proven_fs_usage_t *out, proven_fs_deny_reason_t *deny);

#ifdef __cplusplus
}
#endif

#endif /* PROVEN_FS_WALK_H */
