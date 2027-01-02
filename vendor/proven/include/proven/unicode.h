/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_UNICODE_H
#define PROVEN_UNICODE_H

#include "proven/types.h"
#include "proven/error.h"
#include "proven/allocator.h"
#include "proven/u8str.h"

/**
 * @file unicode.h
 * @brief Case and character classes beyond ASCII, from the Unicode Character Database (RFC-0061).
 *
 * Every answer is a function of the code point (or the text) and, for case, of the rules named in
 * the call: no locale is read and none is kept, so two threads, or two calls, cannot disagree.
 * The case functions do not normalize: a letter with a combining accent and the same letter
 * precomposed are different text to them, and so are composed and decomposed Hangul. Normalize first
 * (NFC or NFD, at the end of this header) when that matters. Pure computation, freestanding.
 */

/** @brief The version of the Unicode Character Database the tables were made from. */
#define PROVEN_UNICODE_VERSION_MAJOR 18
#define PROVEN_UNICODE_VERSION_MINOR 0
#define PROVEN_UNICODE_VERSION_UPDATE 0

// -------------------------------------------------------------
// One code point. A surrogate, or a value above U+10FFFF, is in no class and maps to itself.
// -------------------------------------------------------------

/** @brief The simple mappings, one code point to one; `cp` itself where it has none. Text needs the
 *         full ones below: the capital of U+00DF is two letters, and these leave it alone. */
[[nodiscard]] proven_u32 proven_cp_to_lower(proven_u32 cp);
[[nodiscard]] proven_u32 proven_cp_to_upper(proven_u32 cp);
[[nodiscard]] proven_u32 proven_cp_to_title(proven_u32 cp);
/** @brief Simple case folding (CaseFolding.txt, statuses C and S), for comparing. */
[[nodiscard]] proven_u32 proven_cp_fold(proven_u32 cp);

/** @brief The derived properties Alphabetic, Uppercase, Lowercase, White_Space. */
[[nodiscard]] bool proven_cp_is_alphabetic(proven_u32 cp);
[[nodiscard]] bool proven_cp_is_uppercase(proven_u32 cp);
[[nodiscard]] bool proven_cp_is_lowercase(proven_u32 cp);
[[nodiscard]] bool proven_cp_is_whitespace(proven_u32 cp);
/** @brief General category Nd: a decimal digit of some script. */
[[nodiscard]] bool proven_cp_is_decimal(proven_u32 cp);
/** @brief XID_Start and XID_Continue, the letters an identifier begins and goes on with (UAX #31). */
[[nodiscard]] bool proven_cp_is_id_start(proven_u32 cp);
[[nodiscard]] bool proven_cp_is_id_continue(proven_u32 cp);

// -------------------------------------------------------------
// Text
// -------------------------------------------------------------

/** @brief Whose rules a case mapping follows: those of SpecialCasing.txt. */
typedef enum {
    PROVEN_CASE_ROOT = 0,          /**< every language but the two below */
    PROVEN_CASE_TURKIC = 1,        /**< Turkish and Azerbaijani: i and I are two letters, with and without the dot */
    PROVEN_CASE_LITHUANIAN = 2     /**< the dot of a lower-case i stays under an accent */
} proven_case_t;

/**
 * @brief Append `text` in lower case (upper case) to `str`, growing it, by the full mappings: one code
 *        point may become up to three, and a sigma at a word's end becomes the final one.
 *
 * All or nothing: on failure `str` keeps its old length and content. `text` must not point into
 * `str`'s own storage.
 * @return PROVEN_ERR_INVALID_ENCODING for malformed UTF-8; PROVEN_ERR_INVALID_ARG; PROVEN_ERR_OVERFLOW;
 *         PROVEN_ERR_NOMEM; PROVEN_ERR_OUT_OF_BOUNDS for a borrowed `str` without the room.
 */
[[nodiscard]] proven_err_t proven_u8str_append_lower(proven_allocator_t alloc, proven_u8str_t *str, proven_u8str_view_t text, proven_case_t rules);
[[nodiscard]] proven_err_t proven_u8str_append_upper(proven_allocator_t alloc, proven_u8str_t *str, proven_u8str_view_t text, proven_case_t rules);

/** @brief Append `text` case-folded (full folding, statuses C and F): a key for comparing or a map. As
 *         proven_u8str_append_lower. */
[[nodiscard]] proven_err_t proven_u8str_append_fold(proven_allocator_t alloc, proven_u8str_t *str, proven_u8str_view_t text);

/** @brief Whether two texts are the same once folded; no allocation. A malformed byte equals only
 *         the same malformed byte. A view with a NULL pointer and a size equals nothing. */
[[nodiscard]] bool proven_u8str_view_eq_fold(proven_u8str_view_t a, proven_u8str_view_t b);

// -------------------------------------------------------------
// Normalization (UAX #15, D-56): the two canonical forms
// -------------------------------------------------------------

/**
 * @brief Append `text` to `str` in Normalization Form C (proven_u8str_append_nfc) or D
 *        (proven_u8str_append_nfd), growing it.
 *
 * NFD takes every character apart into its canonical decomposition and puts each run of combining
 * marks in canonical order; NFC does that and then puts together again what composes. Two texts that
 * are canonically equivalent - an accent precomposed or combined, a Hangul syllable whole or as its
 * jamo - come out byte for byte the same. Either form is taken from any text, the other form included.
 * The compatibility forms (NFKC, NFKD) are not here. A text already in the form is copied as it is.
 *
 * All or nothing, as proven_u8str_append_lower: on failure `str` keeps its old length and content.
 * `text` must not point into `str`'s own storage. Besides `str`'s growth, a character with more than
 * 63 marks after it, and a run of more than 32 marks to put in order, take working memory from
 * `alloc`, given back before the call returns; a borrowed `str` with the room and a text that needs
 * neither takes nothing from `alloc`, as the case functions.
 * @return PROVEN_ERR_INVALID_ENCODING for malformed UTF-8; PROVEN_ERR_INVALID_ARG; PROVEN_ERR_OVERFLOW;
 *         PROVEN_ERR_NOMEM; PROVEN_ERR_OUT_OF_BOUNDS for a borrowed `str` without the room.
 */
[[nodiscard]] proven_err_t proven_u8str_append_nfc(proven_allocator_t alloc, proven_u8str_t *str, proven_u8str_view_t text);
[[nodiscard]] proven_err_t proven_u8str_append_nfd(proven_allocator_t alloc, proven_u8str_t *str, proven_u8str_view_t text);

/**
 * @brief Whether `text` is already in NFC (NFD): exactly whether appending it in that form would give
 *        the same bytes. No allocation, and memory that does not grow with the text; the Quick_Check
 *        property answers most text in one pass. False for malformed UTF-8, and for a view with a NULL
 *        pointer and a size.
 */
[[nodiscard]] bool proven_u8str_view_is_nfc(proven_u8str_view_t text);
[[nodiscard]] bool proven_u8str_view_is_nfd(proven_u8str_view_t text);

#endif /* PROVEN_UNICODE_H */
