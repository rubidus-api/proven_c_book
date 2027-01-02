/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_LUAPAT_H
#define PROVEN_LUAPAT_H

/**
 * @file luapat.h
 * @brief Lua 5.4 string pattern matching in C (RFC-0075 phase 3).
 *
 * Implements the full Lua 5.4 pattern syntax and matching rules over raw byte views:
 * character classes (. %a %c %d %g %l %p %s %u %w %x %z and uppercase negations),
 * sets `[...]` / `[^...]`, quantifiers (`*`, `+`, `-`, `?`), captures `(...)`,
 * position captures `()`, back references `%1`..`%9`, balanced delimiter pairs `%bxy`,
 * frontier sets `%f[set]`, anchors `^` and `$` (trailing `$` only), `find`, `gmatch`
 * iteration, and `gsub` substitution.
 *
 * Deliberate differences from stock Lua (RFC-0075 section 5.4):
 * - Offsets and positions are 0-based byte offsets (`init >= s.size` checks past the end;
 *   negative indices are not accepted).
 * - Patterns (and `gsub` replacement templates) are validated upfront before matching, so
 *   malformed patterns always fail with PROVEN_ERR_INVALID_FORMAT regardless of subject text.
 * - Recursion depth is capped at PROVEN_LUAPAT_DEPTH_MAX (200) and matching steps by
 *   `max_steps` (0 means `(s.size + 1) * 1000`), returning PROVEN_ERR_LIMIT when exceeded.
 *   `%b` and the back references `%1`-`%9` cost one step more for every 16 bytes they read.
 * - Matches on single bytes under the C ASCII locale (no UTF-8 interpretation).
 *
 * Pure computation, freestanding-available. Searching and iteration do not allocate;
 * only `proven_luapat_gsub` / `_gsub_fn` append to the caller's `proven_u8str_t`.
 */

#include "proven/types.h"
#include "proven/allocator.h"
#include "proven/u8str.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Maximum capture groups in a Lua pattern (matches Lua 5.4 LUA_MAXCAPTURES). */
#define PROVEN_LUAPAT_CAPTURES_MAX 32u

/** @brief Maximum pattern recursion / nesting depth (matches Lua 5.4 MAXCCALLS). */
#define PROVEN_LUAPAT_DEPTH_MAX 200u

/** @brief Default step budget for `max_steps`: `(s.size + 1) * 1000` (saturating). */
#define PROVEN_LUAPAT_STEPS_AUTO ((proven_u64)0)

/** @brief Unlimited replacement count for `proven_luapat_gsub` / `_gsub_fn`. */
#define PROVEN_LUAPAT_REPLACE_ALL ((proven_size_t)-1)

/** @brief One captured group from a match. */
typedef struct {
    proven_size_t start;    /**< 0-based byte offset in the subject text */
    proven_size_t len;      /**< byte length (0 for a position capture `()`) */
    bool          position; /**< true for `()` position capture (start holds the offset) */
} proven_luapat_cap_t;

/** @brief Stack-allocated iterator state for gmatch-style iteration. No heap allocations. */
typedef struct proven_luapat_iter {
    proven_u8str_view_t s;
    proven_u8str_view_t pat;
    proven_u64          max_steps;
    proven_size_t       pos;
    proven_size_t       last_match;
    bool                has_last_match;
    bool                done;
    bool                validated;
} proven_luapat_iter_t;

/**
 * @brief Callback replacement signature for `proven_luapat_gsub_fn`.
 *
 * Append the replacement bytes into `*out`, OR set `*keep_original = true` to leave
 * `whole` unchanged in the output (like Lua returning false/nil from a gsub callback).
 * Any non-PROVEN_OK error aborts `proven_luapat_gsub_fn` atomically (rolling back `*out`).
 */
typedef proven_err_t (*proven_luapat_replace_fn)(
    void *ctx,
    proven_u8str_view_t whole,
    const proven_luapat_cap_t *caps,
    proven_size_t ncaps,
    proven_allocator_t alloc,
    proven_u8str_t *out,
    bool *keep_original);

/**
 * @brief Validate a Lua pattern without running it against any subject.
 *
 * @return PROVEN_OK; PROVEN_ERR_INVALID_ARG when `pat.ptr == NULL && pat.size > 0`;
 *         PROVEN_ERR_LIMIT when captures exceed PROVEN_LUAPAT_CAPTURES_MAX (32);
 *         PROVEN_ERR_INVALID_FORMAT for unfinished captures, unmatched `)`, trailing `%`,
 *         malformed `[...]`/`%b`/`%f`, or invalid/open `%1`..`%9` back references.
 */
[[nodiscard]]
proven_err_t proven_luapat_validate(proven_u8str_view_t pat);

/**
 * @brief Find the first leftmost match of `pat` in `s` starting at 0-based byte offset `init`.
 *
 * Follows Lua `string.find` semantics: a leading `^` anchors the match at `init`; a trailing
 * `$` (only at the very end of `pat`) anchors at `s.size`.
 *
 * @param init       0-based byte offset in `s` where searching starts; `init > s.size` yields
 *                   `found = false` with `PROVEN_OK` (after pattern validation).
 * @param max_steps  Step budget (`PROVEN_LUAPAT_STEPS_AUTO` for `(s.size + 1) * 1000`).
 * @param found      Required non-NULL output: true if matched.
 * @param start      Optional output: 0-based start byte offset of whole match.
 * @param end        Optional output: 0-based exclusive end byte offset of whole match.
 * @param caps       Optional array receiving capture groups (sized PROVEN_LUAPAT_CAPTURES_MAX).
 * @param ncaps      Optional output: number of captures stored in `caps`.
 * @return PROVEN_OK, PROVEN_ERR_INVALID_ARG, PROVEN_ERR_INVALID_FORMAT, or PROVEN_ERR_LIMIT.
 */
[[nodiscard]]
proven_err_t proven_luapat_find(
    proven_u8str_view_t s,
    proven_u8str_view_t pat,
    proven_size_t init,
    proven_u64 max_steps,
    bool *found,
    proven_size_t *start,
    proven_size_t *end,
    proven_luapat_cap_t caps[PROVEN_LUAPAT_CAPTURES_MAX],
    proven_size_t *ncaps);

/**
 * @brief Initialize a gmatch iterator over `s` using `pat`.
 *
 * Per Lua 5.4, a leading `^` in `pat` is treated as a literal character (not an anchor),
 * and consecutive empty matches ending at the previous match end are skipped (`lastmatch`).
 */
void proven_luapat_iter_init(
    proven_luapat_iter_t *it,
    proven_u8str_view_t s,
    proven_u8str_view_t pat,
    proven_u64 max_steps);

/**
 * @brief Produce the next match from `it`, or `found = false` when exhausted.
 *
 * @return PROVEN_OK, PROVEN_ERR_INVALID_ARG, PROVEN_ERR_INVALID_FORMAT, or PROVEN_ERR_LIMIT.
 */
[[nodiscard]]
proven_err_t proven_luapat_iter_next(
    proven_luapat_iter_t *it,
    bool *found,
    proven_size_t *start,
    proven_size_t *end,
    proven_luapat_cap_t caps[PROVEN_LUAPAT_CAPTURES_MAX],
    proven_size_t *ncaps);

/**
 * @brief Replace up to `max_repl` occurrences of `pat` in `s` using template `repl`.
 *
 * Template escapes follow Lua 5.4: `%%` produces `%`, `%0` (or `%1` when the pattern has 0
 * captures) inserts the whole match, `%1`..`%9` insert capture k (0-based decimal offset for
 * `()` position captures). Any other `%` escape or out-of-range capture index is rejected up
 * front with PROVEN_ERR_INVALID_FORMAT. Results are appended atomically to `*out`.
 *
 * @param max_repl  Maximum substitutions, 0 for a literal copy of `s`, or PROVEN_LUAPAT_REPLACE_ALL.
 * @param count     Optional output: number of matches replaced.
 */
[[nodiscard]]
proven_err_t proven_luapat_gsub(
    proven_allocator_t alloc,
    proven_u8str_view_t s,
    proven_u8str_view_t pat,
    proven_u8str_view_t repl,
    proven_size_t max_repl,
    proven_u64 max_steps,
    proven_u8str_t *out,
    proven_size_t *count);

/**
 * @brief Replace up to `max_repl` occurrences of `pat` in `s` via callback `cb`.
 *
 * Appends atomically to `*out` (rolling back to its original length if an error occurs).
 */
[[nodiscard]]
proven_err_t proven_luapat_gsub_fn(
    proven_allocator_t alloc,
    proven_u8str_view_t s,
    proven_u8str_view_t pat,
    proven_luapat_replace_fn cb,
    void *ctx,
    proven_size_t max_repl,
    proven_u64 max_steps,
    proven_u8str_t *out,
    proven_size_t *count);

#ifdef __cplusplus
}
#endif

#endif /* PROVEN_LUAPAT_H */
