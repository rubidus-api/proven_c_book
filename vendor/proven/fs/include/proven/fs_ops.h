/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_FS_OPS_H
#define PROVEN_FS_OPS_H

/**
 * @file fs_ops.h
 * @brief File management a file manager needs: copy, copy a tree, move, replace while keeping a
 *        backup, remove a tree, a free sibling name, and the OS trash - each with an optional
 *        receipt for undo/redo and audit logs (RFC-0078 phase 4).
 *
 * Hosted only (excluded when PROVEN_FREESTANDING is defined).
 *
 * WHAT EVERY CALL HERE PROMISES
 *
 * - Nothing is lost on failure. A copy writes a staging sibling (`<name>.pvtmp<13 chars>`, see
 *   proven_fs_is_staging_name) and renames it into place only when every byte is in, so a
 *   failure, a full disk or a cancel leaves the destination as it was and removes the staging file.
 *   A move across volumes removes the source only after the copy is complete and closed.
 * - Links are not followed into. A tree is walked through directory handles with links
 *   reported, never traversed: proven_fs_remove_tree removes a link and leaves what it points to.
 * - Protected files stay protected. A file whose owner-write bit is clear (read-only on Windows) is
 *   not replaced or removed unless the call's flags say so (PROVEN_FS_OP_OVERWRITE_READONLY,
 *   PROVEN_FS_OP_FORCE_READONLY) - the rule of proven_fs_write_file_atomic.
 * - Nothing is deleted for good in place of a trash. proven_fs_trash returns
 *   PROVEN_ERR_UNSUPPORTED and leaves the file when the volume has no trash; the caller decides.
 *
 * Paths are UTF-8. Each call has a path form and a scoped form (proven_fs_scope_*, at the end):
 * the scoped form takes paths relative to a proven_fs_scope_t, resolved under its rules and
 * capabilities as fs_scope.h resolves them, and reports a refusal in a proven_fs_deny_reason_t.
 */

#include "proven/fs.h"
#include "proven/fs_scope.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief What to do when the destination name is taken. */
typedef enum {
    PROVEN_FS_CLASH_FAIL = 0,   /**< PROVEN_ERR_EXISTS, decided by the system in the step that creates the name */
    PROVEN_FS_CLASH_SKIP,       /**< leave the existing entry, count it in `items_skipped`, return PROVEN_OK */
    PROVEN_FS_CLASH_OVERWRITE,  /**< replace an existing file (a read-only one only with PROVEN_FS_OP_OVERWRITE_READONLY) */
    PROVEN_FS_CLASH_RENAME_FREE /**< use the name proven_fs_free_name gives: `<stem> (2)<ext>`, ... */
} proven_fs_clash_t;

/** @brief What a tree copy does with a symbolic link (a junction on Windows) it meets. */
typedef enum {
    PROVEN_FS_LINKS_REFUSE = 0, /**< stop with PROVEN_ERR_IS_LINK */
    PROVEN_FS_LINKS_SKIP,       /**< leave it out, count it in `items_skipped` */
    PROVEN_FS_LINKS_COPY,       /**< make a link with the same target text (never its target's contents); a
                                     junction becomes a junction. Where the system makes no link the copy fails */
    PROVEN_FS_LINKS_COPY_OR_SKIP /**< the same, but a link the system refuses to make (Windows without
                                     Developer Mode or the privilege, a file system without links) is left
                                     out and counted in `links_left_out` (since v0.149.0) */
} proven_fs_link_policy_t;

/** @brief Behavior flags for proven_fs_op_opts_t.flags. */
typedef enum {
    PROVEN_FS_OP_FLAGS_NONE          = 0u,
    PROVEN_FS_OP_SYNC                = 1u << 0, /**< sync each copied file before it is renamed into place */
    PROVEN_FS_OP_OVERWRITE_READONLY  = 1u << 1, /**< CLASH_OVERWRITE and a kept backup may replace a read-only file */
    PROVEN_FS_OP_ALLOW_CROSS_VOLUME  = 1u << 2, /**< proven_fs_move may copy then remove across volumes */
    PROVEN_FS_OP_KEEP_PARTIAL        = 1u << 3, /**< a failed tree copy keeps what it made */
    PROVEN_FS_OP_FORCE_READONLY      = 1u << 4  /**< proven_fs_remove_tree removes read-only entries too (a
                                                     cross-volume move removes its copied source whole anyway) */
} proven_fs_op_flags_t;

/**
 * @brief Progress callback: bytes copied so far and the total expected. Return false to cancel,
 *        which ends the call with PROVEN_ERR_CANCELLED and leaves no partial file.
 *
 * Called at least once per file and about every 1 MiB. `total_bytes` is the file's size for
 * proven_fs_copy_file and a move of a file, and 0 (not known) for a tree: measure first with
 * proven_fs_measure_usage when a total is wanted.
 */
typedef bool (*proven_fs_progress_fn)(void *ctx, proven_u64 done_bytes, proven_u64 total_bytes);

/**
 * @brief Called by proven_fs_copy_each and proven_fs_move_each before item `index` of `count`, with
 *        `progress_ctx`. Return false to cancel: that item and the rest are PROVEN_ERR_CANCELLED.
 */
typedef bool (*proven_fs_item_fn)(void *ctx, proven_size_t index, proven_size_t count);

/** @brief The kind of operation a receipt records. */
typedef enum {
    PROVEN_FS_OP_NONE = 0,
    PROVEN_FS_OP_MKDIR,
    PROVEN_FS_OP_COPY_FILE,
    PROVEN_FS_OP_COPY_TREE,
    PROVEN_FS_OP_MOVE,
    PROVEN_FS_OP_RENAME,
    PROVEN_FS_OP_REPLACE_KEEPING,
    PROVEN_FS_OP_REMOVE_TREE,
    PROVEN_FS_OP_TRASH,
    PROVEN_FS_OP_CHMOD,
    PROVEN_FS_OP_SET_ATTRS
} proven_fs_op_kind_t;

/**
 * @brief The receipt of one operation, for undo/redo stacks and audit logs (RFC-0078 7.1).
 *
 * The three path views point into `storage`, one block allocated from
 * proven_fs_op_opts_t.rec_alloc; release it with proven_fs_op_record_release. A receipt is
 * written for failures too (`err` set, paths as far as known), so a log shows what was tried.
 * If that block cannot be allocated the paths are empty and `storage` is NULL; the call still
 * returns the operation's own result, because the operation has already happened.
 *
 * `reversible` is true when the library knows an exact inverse on disk: a copy is undone by
 * removing `dst_path` (inverse PROVEN_FS_OP_REMOVE_TREE), a move by moving `dst_path` back
 * (PROVEN_FS_OP_MOVE), a kept-backup replacement by replacing again from `backup_or_trash_path`
 * (PROVEN_FS_OP_REPLACE_KEEPING), a trash by moving `backup_or_trash_path` back
 * (PROVEN_FS_OP_MOVE; only where the trash item's path is known). A tree removal is not reversible.
 */
typedef struct {
    proven_fs_op_kind_t op;
    proven_fs_op_kind_t inverse_op;
    proven_err_t        err;
    proven_i64          timestamp_ns;           /**< wall time when the call finished, ns since 1970 */
    bool                reversible;
    bool                cross_volume;           /**< the move copied and removed across volumes */
    proven_u8str_view_t src_path;
    proven_u8str_view_t dst_path;               /**< the final name, after CLASH_RENAME_FREE */
    proven_u8str_view_t backup_or_trash_path;
    proven_fs_obj_id_t  src_id;                 /**< zero when not known */
    proven_fs_obj_id_t  dst_id;
    proven_fs_perms_t   prev_perms;             /**< the replaced or removed entry's mode, when one was */
    proven_u32          prev_attrs;
    proven_u64          bytes_transferred;
    proven_size_t       items_affected;
    proven_size_t       items_skipped;
    void               *storage;                /**< owns the path bytes; NULL when there are none */
    proven_size_t       links_left_out;         /**< links PROVEN_FS_LINKS_COPY_OR_SKIP could not make; not in
                                                     `items_skipped` (since v0.149.0) */
} proven_fs_op_record_t;

/** @brief Options for every call in this header. A zeroed struct (or NULL) is the safe default. */
typedef struct {
    proven_fs_clash_t       clash;
    proven_u32              flags;          /**< proven_fs_op_flags_t bits */
    proven_fs_link_policy_t links;
    proven_fs_progress_fn   progress;       /**< may be NULL */
    void                   *progress_ctx;
    proven_fs_op_record_t  *out_rec;        /**< may be NULL; filled on success and on failure */
    proven_allocator_t      rec_alloc;      /**< for out_rec's paths; required when out_rec is set */
    proven_fs_item_fn       item;           /**< may be NULL; only the `_each` copy and move call it (since v0.149.0) */
} proven_fs_op_opts_t;

/**
 * @brief A name in directory `dir` that nothing has: `name` itself when free, else `<stem> (2)<ext>`,
 *        `<stem> (3)<ext>`, ... up to (9999), as a file manager names a copy.
 *
 * Checks without following links; the result fits PROVEN_PATH_NAME_MAX (the stem is shortened on a
 * UTF-8 boundary). A name can be taken between this call and its use: the calls here that use it
 * create with CREATE_NEW or a no-replace rename and try the next name.
 * @return the bare name (not joined to `dir`); PROVEN_ERR_INVALID_ARG for a name
 *         proven_path_name_ok refuses; PROVEN_ERR_LIMIT past (9999).
 */
[[nodiscard]]
proven_result_u8str_t proven_fs_free_name(proven_allocator_t alloc, proven_u8str_view_t dir, proven_u8str_view_t name);

/**
 * @brief Copy the regular file `src` to `dst` through a staging sibling.
 *
 * `src` is followed if it is a link; `dst` is a name in an existing directory, never written
 * through (a link at `dst` counts as taken). The two are compared by object identity on open
 * handles before anything is created: the same file (one path, hard links, a link to it) is
 * PROVEN_ERR_INVALID_ARG, except under CLASH_RENAME_FREE, which copies it beside itself. The copy takes the source's permission bits and modification time,
 * is written under owner-only permissions until complete, and replaces an existing `dst` only by
 * rename (CLASH_OVERWRITE). Linux uses copy_file_range where the kernel allows it. Windows copies
 * with CopyFileExW into the staging name, so alternate data streams (a download's Mark of the Web)
 * and attributes come along and a network share can copy on the server; progress and cancel go
 * through its callback, and where it cannot copy the bytes are read and written as elsewhere.
 * The scoped form never uses CopyFileExW (it reopens by name) and copies the file's data only.
 * @return PROVEN_ERR_EXISTS (CLASH_FAIL), PROVEN_ERR_PERMISSION for a read-only `dst`,
 *         PROVEN_ERR_INVALID_STATE when `src` is not a regular file, PROVEN_ERR_NO_SPACE,
 *         PROVEN_ERR_CANCELLED, or the error of the step that failed.
 */
[[nodiscard]]
proven_err_t proven_fs_copy_file(proven_allocator_t alloc, proven_u8str_view_t src, proven_u8str_view_t dst,
                                 const proven_fs_op_opts_t *opts);

/**
 * @brief Copy the directory tree `src` to `dst`.
 *
 * Walks `src` (itself followed if it is a link) through directory handles without following the
 * links below it (`opts->links` decides what a link becomes) and refuses a `dst` inside `src` (by object identity of every existing ancestor
 * of `dst`) with PROVEN_ERR_INVALID_ARG. Files are copied as proven_fs_copy_file copies them;
 * directories get their source's permission bits and times when they are complete.
 *
 * Clash: CLASH_FAIL needs `dst` free; CLASH_RENAME_FREE copies to a free name, beside itself when
 * `dst` is `src` (PROVEN_ERR_INVALID_ARG until v0.149.0, as under the others); CLASH_SKIP and
 * CLASH_OVERWRITE merge into an existing `dst` directory, skipping or replacing each file
 * that is already there. Entries other than files, directories and links are skipped.
 * When this call created `dst` and fails, it removes `dst` again unless PROVEN_FS_OP_KEEP_PARTIAL;
 * a merge into an existing directory is not rolled back.
 */
[[nodiscard]]
proven_err_t proven_fs_copy_tree(proven_allocator_t alloc, proven_u8str_view_t src, proven_u8str_view_t dst,
                                 const proven_fs_op_opts_t *opts);

/**
 * @brief Move (rename) `src` - a file, link or directory - to `dst`.
 *
 * On one volume this is one rename: atomic, and with CLASH_FAIL a taken `dst` is refused in the
 * same step (by proven_fs_rename_at without `replace`, and its hard-link form where it says so). Across volumes it is PROVEN_ERR_UNSUPPORTED unless PROVEN_FS_OP_ALLOW_CROSS_VOLUME:
 * then the source is copied and removed only after the copy is complete, and the receipt says
 * `cross_volume`. A tree is copied whole - links inside it as links, read-only entries and
 * staging-named files too - and `opts->links` is not consulted; a tree holding anything that
 * cannot be copied (a FIFO, a device, an entry a merge skipped) is refused with
 * PROVEN_ERR_INVALID_STATE before its source is touched, what was copied taken away again. A
 * link at `src` itself is refused. A failure in the copy leaves the source untouched; a failure
 * removing it afterwards returns that error with both copies present.
 */
[[nodiscard]]
proven_err_t proven_fs_move(proven_allocator_t alloc, proven_u8str_view_t src, proven_u8str_view_t dst,
                            const proven_fs_op_opts_t *opts);

/**
 * @brief Put the file `replacement` in place of `target`, keeping the old `target` as `backup`.
 *
 * Afterwards `target` holds the replacement's file, `backup` the former target, and the name
 * `replacement` is gone. Readers of `target` never find it missing: POSIX hard-links a staging
 * name beside `backup` to the old file, renames `replacement` over `target`, and only then renames
 * the staging name over `backup` (a file system without hard links gets renames, rolled back on
 * failure); Windows uses ReplaceFileW, which also keeps the target's attributes and ACL. On POSIX
 * a failed swap leaves `target`, `replacement` and an older `backup` as they were; should the last
 * rename fail, the target is already replaced, the error is returned, and the receipt's
 * `backup_or_trash_path` names the staging name holding the old file. On Windows a swap the system
 * undoes half way (the replacement could not be moved in) puts the old target back but loses an
 * older `backup`. A `target` that does not
 * exist is a plain rename and no backup. All three must be on one volume. An existing `backup` is
 * replaced; a read-only one only with PROVEN_FS_OP_OVERWRITE_READONLY. `backup` may be empty: then
 * the old file is not kept.
 */
[[nodiscard]]
proven_err_t proven_fs_replace_keeping(proven_allocator_t alloc, proven_u8str_view_t target,
                                       proven_u8str_view_t replacement, proven_u8str_view_t backup,
                                       const proven_fs_op_opts_t *opts);

/**
 * @brief Remove `path` and, for a directory, everything below it.
 *
 * Children first, through directory handles: a link or junction is removed as a link and never
 * entered. A read-only file or directory stops the removal with PROVEN_ERR_PERMISSION unless
 * PROVEN_FS_OP_FORCE_READONLY, which clears the mark first. A link at `path` itself is removed as
 * a link. A directory on another file system (a mount point) inside the tree is not entered:
 * PROVEN_ERR_INVALID_STATE. A missing `path` is PROVEN_ERR_NOT_FOUND. On failure what was removed stays removed; the
 * receipt counts it.
 */
[[nodiscard]]
proven_err_t proven_fs_remove_tree(proven_allocator_t alloc, proven_u8str_view_t path, const proven_fs_op_opts_t *opts);

/**
 * @brief Whether `path` can go to the OS trash without being deleted for good.
 *
 * Windows: a path on a fixed drive (not a share, a removable or a network drive). Elsewhere: the
 * freedesktop.org home trash (`$XDG_DATA_HOME/Trash`, default `~/.local/share/Trash`) when it is on
 * the same file system as `path`; else the trash at the mount point of `path` (see proven_fs_trash)
 * when it is usable or the caller could make it. Nothing is made. No home at all: no trash.
 */
[[nodiscard]]
proven_err_t proven_fs_has_trash(proven_allocator_t scratch, proven_u8str_view_t path, bool *out);

/**
 * @brief Move `path` to the OS trash, never showing UI and never deleting for good in its place.
 *
 * Windows: IFileOperation (ole32 and shell32 loaded at run time, on a thread of its own) on a
 * fixed drive, with no window. Where the shell would delete the item for good instead - a file too
 * large for the Recycle Bin, a drive whose bin is turned off - the call is PROVEN_ERR_UNSUPPORTED
 * and the item stays where it was. A path the shell cannot take as it is (MAX_PATH or longer, a
 * name ending in a dot or a space, a device's name; since v0.142.0) goes by its 8.3 form when
 * Windows keeps one, else after one rename on its own volume to the nearest folder above it the
 * shell takes (the bin then names that folder as where it came from); when the bin refuses it is
 * renamed back, and when that fails the call is PROVEN_ERR_IO with the receipt's
 * `backup_or_trash_path` naming where it is. An alternate data stream is UNSUPPORTED.
 *
 * Elsewhere: the freedesktop.org Trash Specification 1.0 - the `.trashinfo` is created first with
 * CREATE_NEW to reserve the name, then the item is renamed into `files/`, never copied; the
 * receipt's `backup_or_trash_path` is that path. The home trash takes an item on its own file
 * system. Since v0.142.0 an item elsewhere goes to the trash at its mount point (`$topdir`):
 * `$topdir/.Trash/$uid` when `$topdir/.Trash` is a directory, not a link, with the sticky bit,
 * else `$topdir/.Trash-$uid`, made owner-only when missing; either is used only when it is a
 * directory owned by the caller that no one else may enter, and its `Path=` is relative to
 * `$topdir`. A trashed directory gets its line in that trash's `directorysizes` (a failure to
 * write that cache does not fail the call).
 * @return PROVEN_ERR_UNSUPPORTED, with `path` untouched, when proven_fs_has_trash says no or the
 *         trash it named cannot be used, and on Windows when the shell would delete it for good.
 */
[[nodiscard]]
proven_err_t proven_fs_trash(proven_allocator_t alloc, proven_u8str_view_t path, const proven_fs_op_opts_t *opts);

/**
 * @brief proven_fs_trash for `count` paths in order, stopping at the first failure.
 *
 * `*out_done` (may be NULL) receives how many went to the trash. The receipt, when asked for,
 * describes the whole call: `items_affected` and the first failing path as `src_path`.
 */
[[nodiscard]]
proven_err_t proven_fs_trash_many(proven_allocator_t alloc, const proven_u8str_view_t *paths, proven_size_t count,
                                  const proven_fs_op_opts_t *opts, proven_size_t *out_done);

/**
 * @brief proven_fs_trash for each of `count` paths, going on past a failure (since v0.142.0, D-106).
 *
 * `errs[i]` receives each item's result (`errs` holds `count`), `*out_done` (may be NULL) how many
 * went to the trash. On Windows the paths the shell takes as they are go in batched shell runs,
 * each item still refused and left in place where the shell would delete it for good; a path that
 * needs the rename of proven_fs_trash goes alone. An item named twice, or inside an earlier one,
 * is PROVEN_ERR_NOT_FOUND once the first has gone. The receipt, when asked for, describes the whole
 * call: `items_affected`, the first failing path as `src_path`, and, when an item renamed for the
 * shell could not be put back, where it is as `backup_or_trash_path`.
 * @return PROVEN_OK when every item went; else the first failing item's error.
 */
[[nodiscard]]
proven_err_t proven_fs_trash_each(proven_allocator_t alloc, const proven_u8str_view_t *paths, proven_size_t count,
                                  const proven_fs_op_opts_t *opts, proven_err_t *errs, proven_size_t *out_done);

/** @brief What became of one item of proven_fs_copy_each or proven_fs_move_each. */
typedef struct {
    proven_err_t          err;      /**< PROVEN_OK also when it was skipped */
    bool                  skipped;  /**< nothing was made or moved: the name was taken under CLASH_SKIP, or the item
                                         is a link the policy left out */
    proven_fs_op_record_t rec;      /**< the item's receipt as proven_fs_copy_file, _copy_tree or _move writes it;
                                         `dst_path` is the name it got. No paths, and never `reversible`, when
                                         proven_fs_op_opts_t.rec_alloc is not set */
} proven_fs_each_t;

/**
 * @brief Copy each of `count` files, directories and links into the directory `dst_dir`, under its
 *        own last name, going on past a failure (since v0.149.0).
 *
 * A file is copied as proven_fs_copy_file copies it and a directory as proven_fs_copy_tree does, so a
 * failed copy leaves what was at its name. An item that is itself a link is not followed: `links`
 * decides, as for a link in a tree (PROVEN_FS_LINKS_REFUSE: PROVEN_ERR_IS_LINK), and a link copied
 * keeps its target text. `results[i]` says what became of each item; release them with
 * proven_fs_each_release.
 *
 * When the name is taken in `dst_dir`:
 * - a directory onto a directory, CLASH_SKIP or CLASH_OVERWRITE: merged file by file, a file already
 *   there kept or replaced; a merge that fails part way is not rolled back;
 * - CLASH_OVERWRITE, a file onto a directory or a directory onto a file: PROVEN_ERR_INVALID_STATE; a
 *   link onto anything else: PROVEN_ERR_EXISTS;
 * - CLASH_OVERWRITE never replaces what an earlier item of the same call put there (two items of one
 *   name): PROVEN_ERR_EXISTS for the later one;
 * - the item itself (`dst_dir` is where it is): a copy beside it under CLASH_RENAME_FREE, skipped
 *   under CLASH_SKIP, PROVEN_ERR_EXISTS or PROVEN_ERR_INVALID_ARG under the others; it is not touched.
 * A directory whose `dst_dir` is itself or below it is PROVEN_ERR_INVALID_ARG; the others go on.
 *
 * `progress` gets the bytes of the whole call so far and a total of 0 (not known); `item` is called
 * before each item. When either cancels, the item under way and those after it are
 * PROVEN_ERR_CANCELLED; the ones before stay done. The receipt `out_rec`, when asked for, sums the
 * call: the counts, `dst_dir`, and the first failing item as `src_path`.
 * @param out_done how many were copied: not failed and not skipped; may be NULL.
 * @return PROVEN_OK when no item failed (skipped ones do not count as failed); PROVEN_ERR_CANCELLED;
 *         else the first failing item's error. When `dst_dir` cannot be opened every item has that error.
 */
[[nodiscard]]
proven_err_t proven_fs_copy_each(proven_allocator_t alloc, const proven_u8str_view_t *srcs, proven_size_t count,
                                 proven_u8str_view_t dst_dir, const proven_fs_op_opts_t *opts,
                                 proven_fs_each_t *results, proven_size_t *out_done);

/**
 * @brief Move each of `count` entries into the directory `dst_dir`, as proven_fs_move moves one,
 *        going on past a failure (since v0.149.0).
 *
 * As proven_fs_copy_each, but for these:
 * - a directory is never merged into one that is there: CLASH_SKIP skips it whole, CLASH_OVERWRITE is
 *   PROVEN_ERR_INVALID_STATE, on one volume and across two, and both stay as they were;
 * - an item already in `dst_dir` is PROVEN_ERR_INVALID_ARG under CLASH_RENAME_FREE too: there is
 *   nothing to move;
 * - a link moves as a link and `links` is not consulted; across volumes it is PROVEN_ERR_IS_LINK;
 * - an item named twice, or inside an earlier one, is PROVEN_ERR_NOT_FOUND once the first has gone.
 * Another volume needs PROVEN_FS_OP_ALLOW_CROSS_VOLUME, else its items are PROVEN_ERR_UNSUPPORTED.
 */
[[nodiscard]]
proven_err_t proven_fs_move_each(proven_allocator_t alloc, const proven_u8str_view_t *srcs, proven_size_t count,
                                 proven_u8str_view_t dst_dir, const proven_fs_op_opts_t *opts,
                                 proven_fs_each_t *results, proven_size_t *out_done);

/** @brief Release the receipts in `results` (paths from `rec_alloc`) and zero all `count`. NULL is fine. */
void proven_fs_each_release(proven_allocator_t rec_alloc, proven_fs_each_t *results, proven_size_t count);

/** @brief Release the path storage of `rec` (allocated from `alloc`) and zero it. NULL is fine. */
void proven_fs_op_record_release(proven_allocator_t alloc, proven_fs_op_record_t *rec);

/** @brief Lower-case name of `kind` as the log line writes it ("copy_file"), "unknown" otherwise. */
[[nodiscard]]
const char *proven_fs_op_kind_name(proven_fs_op_kind_t kind);

/**
 * @brief Format `rec` as one log line (no newline) into `out`.
 *
 * `<RFC 3339 UTC time> op=<kind> result=<PROVEN_OK|error name> reversible=<0|1> inverse=<kind>
 * cross_volume=<0|1> src="..." dst="..." backup="..." src_id=<vol>:<hi>:<lo> dst_id=...
 * bytes=<n> items=<n> skipped=<n> prev_perms=<octal> prev_attrs=0x<hex>` - ids in hexadecimal -
 * and ` links_left_out=<n>` after that when it is not 0.
 * In the quoted strings `"` and `\` are escaped with `\`, tab/newline/return as `\t` `\n` `\r`,
 * and any other control byte, DEL or byte that is not valid UTF-8 as `\xHH`, so a line never
 * splits and always parses.
 * @return PROVEN_ERR_OUT_OF_BOUNDS when `cap` is too small; `*len` then holds the length needed.
 */
[[nodiscard]]
proven_err_t proven_fs_op_record_format(const proven_fs_op_record_t *rec, proven_byte_t *out, proven_size_t cap,
                                        proven_size_t *len);

/** @brief Append the line of proven_fs_op_record_format and a `\n` to `*log`. */
[[nodiscard]]
proven_err_t proven_fs_op_record_append_log(proven_allocator_t alloc, proven_u8str_t *log,
                                            const proven_fs_op_record_t *rec);

/* ------------------------------------------------------------------------------------------ */
/* Scoped forms (D-103)                                                                        */
/* ------------------------------------------------------------------------------------------ */

/*
 * The calls above on paths relative to a proven_fs_scope_t. Every directory on the way to the
 * last name is opened through the scope's root handle and checked against its rules as
 * proven_fs_scope_open_dir checks it; the last name is never followed, and an existing one is
 * checked against NO_HARDLINKED_FILES and NO_CROSS_MOUNT. Inside a tree those two rules hold for
 * every entry: a file with more than one hard link, or a directory on another file system, stops
 * the call with PROVEN_ERR_PERMISSION. A link inside a tree is never followed; a scoped call makes
 * no link (one could point anywhere), so PROVEN_FS_LINKS_COPY and _COPY_OR_SKIP are
 * PROVEN_ERR_INVALID_ARG and a
 * cross-volume move of a tree holding a link is refused like one holding a FIFO.
 *
 * Capabilities each call needs (proven_fs_cap_t), beyond TRAVERSE for a path with a directory:
 *   copy_file    source READ; destination CREATE | WRITE (and DELETE for CLASH_OVERWRITE)
 *   copy_tree    source READ | TRAVERSE; destination CREATE | WRITE | TRAVERSE (and DELETE)
 *   move         source RENAME; destination RENAME | CREATE (and DELETE); across volumes also
 *                source READ | TRAVERSE | DELETE and destination WRITE | TRAVERSE
 *   replace_keeping  RENAME | CREATE | DELETE
 *   remove_tree  DELETE (and TRAVERSE for a directory)
 *   trash        DELETE
 *   free_name    READ | TRAVERSE
 * A missing capability is PROVEN_ERR_PERMISSION with `deny->kind` PROVEN_FS_DENY_CAPABILITY.
 *
 * `deny` may be NULL; otherwise it is cleared first and holds the refusal's kind and error. The
 * receipt's paths are the scope-relative paths as given. Two scopes may be the same pointer;
 * a copy or move between two scopes is one between their directories.
 */

/** @brief proven_fs_free_name in the directory `dir_rel` (empty: the root) of `scope`. */
[[nodiscard]]
proven_result_u8str_t proven_fs_scope_free_name(proven_allocator_t alloc, const proven_fs_scope_t *scope,
                                                proven_u8str_view_t dir_rel, proven_u8str_view_t name,
                                                proven_fs_deny_reason_t *deny);

/** @brief proven_fs_copy_file from `src_rel` in `src_scope` to `dst_rel` in `dst_scope`; the source is opened by proven_fs_scope_open_file. */
[[nodiscard]]
proven_err_t proven_fs_scope_copy_file(proven_allocator_t alloc, const proven_fs_scope_t *src_scope,
                                       proven_u8str_view_t src_rel, const proven_fs_scope_t *dst_scope,
                                       proven_u8str_view_t dst_rel, const proven_fs_op_opts_t *opts,
                                       proven_fs_deny_reason_t *deny);

/** @brief proven_fs_copy_tree between scopes; links only REFUSE or SKIP; `src_rel` may not be empty. */
[[nodiscard]]
proven_err_t proven_fs_scope_copy_tree(proven_allocator_t alloc, const proven_fs_scope_t *src_scope,
                                       proven_u8str_view_t src_rel, const proven_fs_scope_t *dst_scope,
                                       proven_u8str_view_t dst_rel, const proven_fs_op_opts_t *opts,
                                       proven_fs_deny_reason_t *deny);

/** @brief proven_fs_move between scopes (or within one). */
[[nodiscard]]
proven_err_t proven_fs_scope_move(proven_allocator_t alloc, const proven_fs_scope_t *src_scope, proven_u8str_view_t src_rel,
                                  const proven_fs_scope_t *dst_scope, proven_u8str_view_t dst_rel,
                                  const proven_fs_op_opts_t *opts, proven_fs_deny_reason_t *deny);

/**
 * @brief proven_fs_replace_keeping on three paths in `scope`; `backup_rel` empty keeps nothing.
 *
 * On Windows ReplaceFileW takes paths: they are made from the on-disk names of the opened parent
 * directories, so a directory renamed between that and the call can redirect it - the POSIX form
 * works on the handles throughout.
 */
[[nodiscard]]
proven_err_t proven_fs_scope_replace_keeping(proven_allocator_t alloc, const proven_fs_scope_t *scope,
                                             proven_u8str_view_t target_rel, proven_u8str_view_t replacement_rel,
                                             proven_u8str_view_t backup_rel, const proven_fs_op_opts_t *opts,
                                             proven_fs_deny_reason_t *deny);

/** @brief proven_fs_remove_tree of `rel` in `scope`. */
[[nodiscard]]
proven_err_t proven_fs_scope_remove_tree(proven_allocator_t alloc, const proven_fs_scope_t *scope, proven_u8str_view_t rel,
                                         const proven_fs_op_opts_t *opts, proven_fs_deny_reason_t *deny);

/**
 * @brief proven_fs_trash of `rel` in `scope`: the item leaves the scope for the OS trash.
 *
 * POSIX moves it through the opened parent handle; Windows hands the shell the on-disk path of
 * that parent and the last name (the same caveat as proven_fs_scope_replace_keeping). A path the
 * shell cannot take as it is goes only by its 8.3 form here, never renamed for the shell - a
 * rename by path could step outside the scope - so without one it is `PROVEN_ERR_UNSUPPORTED`.
 */
[[nodiscard]]
proven_err_t proven_fs_scope_trash(proven_allocator_t alloc, const proven_fs_scope_t *scope, proven_u8str_view_t rel,
                                   const proven_fs_op_opts_t *opts, proven_fs_deny_reason_t *deny);

#ifdef __cplusplus
}
#endif

#endif /* PROVEN_FS_OPS_H */
