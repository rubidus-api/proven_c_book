/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_FS_WATCH_H
#define PROVEN_FS_WATCH_H

#include "proven/types.h"
#include "proven/error.h"
#include "proven/allocator.h"
#include "proven/u8str.h"
#include "proven/time.h"

/**
 * @file fs_watch.h
 * @brief Directory change watching (RFC-0070 P3, D-117).
 *
 * Hosted only. Reports creations, removals, renames, modifications, attribute changes, and
 * overflow (events lost; rescan). Event paths are borrowed UTF-8 views relative to the watched
 * root using '/' on every platform, valid until the next proven_fs_watch_next or
 * proven_fs_watch_close call.
 *
 * Platform notes:
 * - Linux: inotify, one watch per directory of the subtree (never follows directory symlinks).
 *   IN_MODIFY reports PROVEN_FS_WATCH_MODIFIED and IN_ATTRIB reports PROVEN_FS_WATCH_ATTRIBUTES.
 *   When a new subdirectory appears under subtree mode, PROVEN_FS_WATCH_OVERFLOW is queued for
 *   that subdirectory's relative path so entries created before its watch was installed are not
 *   silently missed.
 * - Windows: ReadDirectoryChangesW over the directory (or whole subtree), armed in open so
 *   changes before proven_loop_fs_watch_attach are kept. Content, size, attribute, and security
 *   changes all report PROVEN_FS_WATCH_MODIFIED (PROVEN_FS_WATCH_ATTRIBUTES is not emitted
 *   separately on Windows).
 * - Other targets (including macOS): proven_fs_watch_open and proven_fs_watch_open_ex return
 *   PROVEN_ERR_UNSUPPORTED.
 *
 * No `is_dir` field is exposed because Windows ReadDirectoryChangesW does not carry it.
 * For integration with proven_loop_t, see loop_fs_watch.h.
 */

/** @brief Default event buffer size in bytes when options->buffer_bytes is 0. */
#define PROVEN_FS_WATCH_DEFAULT_BUFFER ((proven_size_t)65536)

/** @brief Minimum accepted non-zero options->buffer_bytes. */
#define PROVEN_FS_WATCH_MIN_BUFFER ((proven_size_t)256)

/** @brief Opaque directory watch handle. */
typedef struct proven_fs_watch proven_fs_watch_t;

/** @brief Kind of directory change event. */
typedef enum proven_fs_watch_kind {
    PROVEN_FS_WATCH_CREATED    = 1, /**< Entry created or moved into the watched tree. */
    PROVEN_FS_WATCH_REMOVED    = 2, /**< Entry removed or moved out of the watched tree. */
    PROVEN_FS_WATCH_RENAMED    = 3, /**< Entry renamed within the watched tree (`old_path` -> `path`). */
    PROVEN_FS_WATCH_MODIFIED   = 4, /**< Entry content (or on Windows, attribute/security) changed. */
    PROVEN_FS_WATCH_ATTRIBUTES = 5, /**< Entry metadata changed (Linux IN_ATTRIB). */
    PROVEN_FS_WATCH_OVERFLOW   = 6, /**< Events may have been lost; rescan `path` (or root when empty). */
} proven_fs_watch_kind_t;

/**
 * @brief One directory change event.
 *
 * `path` and `old_path` are borrowed from the watch and remain valid only until the next
 * proven_fs_watch_next or proven_fs_watch_close call on the same watch.
 */
typedef struct proven_fs_watch_event {
    proven_fs_watch_kind_t kind;
    proven_u8str_view_t path;     /**< Watched-root-relative '/' path; empty for root OVERFLOW. */
    proven_u8str_view_t old_path; /**< Previous relative '/' path for RENAMED; empty otherwise. */
} proven_fs_watch_event_t;

/** @brief Options for proven_fs_watch_open_ex. Zero-initialise and set what you need. */
typedef struct proven_fs_watch_options {
    bool subtree;                 /**< true: watch subdirectories without following symlinks/junctions. */
    proven_size_t buffer_bytes;   /**< Raw event buffer size; 0 -> PROVEN_FS_WATCH_DEFAULT_BUFFER. */
    proven_size_t max_watches;    /**< Linux inotify watch cap (including root); 0 -> unlimited. */
} proven_fs_watch_options_t;

/** @brief Result returning a directory watch handle. */
typedef struct {
    proven_err_t err;
    proven_fs_watch_t *value;
} proven_result_fs_watch_t;

/**
 * @brief Open a watch on directory `dir`.
 *
 * Equivalent to proven_fs_watch_open_ex with default buffer size and no watch cap.
 */
[[nodiscard]]
proven_result_fs_watch_t proven_fs_watch_open(proven_allocator_t alloc, proven_u8str_view_t dir, bool subtree);

/**
 * @brief Open a watch on directory `dir` with explicit options (`options` may be NULL).
 *
 * @return PROVEN_OK; PROVEN_ERR_INVALID_ARG if `alloc` is invalid, `dir` is empty/not a directory/
 *         contains NUL, or non-zero `buffer_bytes` < PROVEN_FS_WATCH_MIN_BUFFER;
 *         PROVEN_ERR_NOT_FOUND, PROVEN_ERR_PERMISSION, PROVEN_ERR_NO_SPACE (watch limit / ENOSPC),
 *         PROVEN_ERR_NOMEM, PROVEN_ERR_UNSUPPORTED, or PROVEN_ERR_IO.
 */
[[nodiscard]]
proven_result_fs_watch_t proven_fs_watch_open_ex(proven_allocator_t alloc, proven_u8str_view_t dir,
                                                 const proven_fs_watch_options_t *options);

/**
 * @brief Retrieve the next pending event without blocking.
 *
 * @return PROVEN_OK when `*out` was filled; PROVEN_ERR_AGAIN when no event is ready;
 *         PROVEN_ERR_INVALID_ARG if `watch` or `out` is NULL; PROVEN_ERR_NOMEM or PROVEN_ERR_IO.
 */
[[nodiscard]]
proven_err_t proven_fs_watch_next(proven_fs_watch_t *watch, proven_fs_watch_event_t *out);

/**
 * @brief Block until at least one event is ready or monotonic deadline `until` expires.
 *
 * Standalone helper for callers not using proven_loop_t (including PROVEN_NO_NET builds).
 * Returns PROVEN_ERR_BUSY while the watch is attached to a proven_loop_t.
 *
 * @return PROVEN_OK when ready; PROVEN_ERR_TIMEOUT if `until` elapsed;
 *         PROVEN_ERR_BUSY if attached to a loop; PROVEN_ERR_INVALID_ARG or PROVEN_ERR_IO.
 */
[[nodiscard]]
proven_err_t proven_fs_watch_wait(proven_fs_watch_t *watch, proven_time_t until);

/** @brief Close and free a watch handle. NULL is accepted. Must not be called while attached to a loop. */
void proven_fs_watch_close(proven_fs_watch_t *watch);

#endif /* PROVEN_FS_WATCH_H */
