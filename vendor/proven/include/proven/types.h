/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_TYPES_H
#define PROVEN_TYPES_H

/**
 * @file types.h
 * @brief Fundamental type definitions for the proven library.
 * Strictly adheres to C23 standards and the SPEC v1.12.
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
/*
 * <stdalign.h> makes `alignof`/`alignas` available as macros under the older
 * `-std=c2x` fallback (and C11/C17), where they are not yet keywords. In C23
 * the header is empty and these are real keywords, so including it is harmless.
 * It lives in this foundation header - which every translation unit pulls in --
 * so any `.c` using `alignof` is covered regardless of its own include list.
 */
#include <stdalign.h>

#if defined(__has_include)
#  if __has_include(<uchar.h>)
#    include <uchar.h>
#    define PROVEN_HAS_UCHAR_H 1
#  endif
#else
#  include <uchar.h>
#  define PROVEN_HAS_UCHAR_H 1
#endif

#ifndef UINTPTR_MAX
#error "proven requires uintptr_t support and assumes a conventional flat-address system model for arena range checks."
#endif

/* Fixed-width integer types (No _t suffix as per SPEC) */
typedef int8_t         proven_i8;
typedef int16_t        proven_i16;
typedef int32_t        proven_i32;
typedef int64_t        proven_i64;

typedef uint8_t        proven_u8;
#if defined(PROVEN_HAS_UCHAR_H)
typedef char16_t       proven_u16;
#else
typedef uint_least16_t proven_u16;
#endif
typedef uint32_t       proven_u32;
typedef uint64_t       proven_u64;

/**
 * @brief byte type for memory access.
 * The only type allowed to alias any object representation in C.
 */
typedef unsigned char  proven_byte_t;

/* Semantic types (With _t suffix) */

/**
 * @brief Type for sizes and indices. 
 * Matches standard size_t for optimal platform alignment.
 */
typedef size_t         proven_size_t;

#ifndef PROVEN_SIZE_MAX
#define PROVEN_SIZE_MAX ((proven_size_t)SIZE_MAX)
#endif

/**
 * @brief Type for pointer differences and offsets.
 * Matches standard ptrdiff_t.
 */
typedef ptrdiff_t      proven_ptrdiff_t;

/**
 * @brief Types for holding pointers as integers.
 */
typedef intptr_t       proven_intptr_t;
typedef uintptr_t      proven_uintptr_t;

/**
 * @brief Checked integer arithmetic.
 * Wrapped with PROVEN_ prefix to maintain isolation and ensure safety.
 * Requires C23 <stdckdint.h> or compiler-specific built-ins.
 */
#if defined(__has_include) && __has_include(<stdckdint.h>)
    #include <stdckdint.h>
    #define PROVEN_CKD_ADD(res, a, b) ckd_add(res, a, b)
    #define PROVEN_CKD_SUB(res, a, b) ckd_sub(res, a, b)
    #define PROVEN_CKD_MUL(res, a, b) ckd_mul(res, a, b)
#elif defined(__GNUC__) || defined(__clang__)
    #define PROVEN_CKD_ADD(res, a, b) __builtin_add_overflow((a), (b), (res))
    #define PROVEN_CKD_SUB(res, a, b) __builtin_sub_overflow((a), (b), (res))
    #define PROVEN_CKD_MUL(res, a, b) __builtin_mul_overflow((a), (b), (res))
#else
    // Fallback: If neither built-ins nor C23 are available, the core library 
    // explicitly fails to guard against unsafe overflow behavior on legacy or 
    // restricted compilers. MSVC is not supported (incomplete C23); it may be later,
    // which would need its overflow intrinsics wired in here.
    #error "proven requires C23 <stdckdint.h> or compiler overflow builtins (__builtin_*_overflow)."
#endif

/** @brief A search's "not found": no index is this large. (Since RFC-0058 here, for every header
 *         that searches; u8str.h had it before.) */
#define PROVEN_INDEX_NOT_FOUND ((proven_size_t)-1)

/**
 * @brief Core error codes for the proven library.
 */
typedef enum {
    PROVEN_OK = 0,
    PROVEN_ERR_NOMEM,
    PROVEN_ERR_OUT_OF_BOUNDS,
    PROVEN_ERR_INVALID_ENCODING,
    PROVEN_ERR_INVALID_ARG,
    PROVEN_ERR_IO,
    PROVEN_ERR_NOT_FOUND,
    PROVEN_ERR_INVALID_STATE,
    PROVEN_ERR_NEED_MORE,
    PROVEN_ERR_OVERFLOW,
    PROVEN_ERR_UNSUPPORTED,
    PROVEN_ERR_AGAIN,
    PROVEN_ERR_EOF,
    PROVEN_ERR_BUSY,
    PROVEN_ERR_PERMISSION,
    PROVEN_ERR_INVALID_FORMAT,
    PROVEN_ERR_EXISTS,
    PROVEN_ERR_TIMEOUT,
    PROVEN_ERR_REFUSED,
    PROVEN_ERR_RESET,
    PROVEN_ERR_UNREACHABLE,
    PROVEN_ERR_UNTRUSTED,
    PROVEN_ERR_EXPIRED,
    PROVEN_ERR_NOT_YET_VALID,
    PROVEN_ERR_NAME_MISMATCH,
    PROVEN_ERR_PROTOCOL,
    PROVEN_ERR_CANCELLED,
    /** A link (symlink, junction, any reparse point) stands where the call does not follow one:
     *  a name under a directory handle (fs.h, RFC-0070). Told apart from PROVEN_ERR_PERMISSION so
     *  that a server can log "a link was planted here" as what it is. */
    PROVEN_ERR_IS_LINK,
    /** A limit on the work or the size was reached: one the caller set (a regular expression's
     *  steps, a scratch area's bytes) or one the library documents (a pattern's length). Not a
     *  "no" to the question asked: the answer is not known (regex.h, RFC-0075). */
    PROVEN_ERR_LIMIT,
    /** No space left on device or disk quota exceeded (ENOSPC, EDQUOT, ERROR_DISK_FULL,
     *  ERROR_HANDLE_DISK_FULL) (fs.h, RFC-0078). */
    PROVEN_ERR_NO_SPACE,
    /** A file of the library's own is damaged: its checksum, its lengths or its parts do not agree
     *  (tdb.h, RFC-0074). Told apart from PROVEN_ERR_INVALID_FORMAT, which is a file of some other
     *  kind: the answer to this one is a backup. */
    PROVEN_ERR_CORRUPT
} proven_err_t;

/**
 * @brief The last proven_err_t code in this version. It moves when a code is added.
 *
 * Compare against this, not against a code you happened to know was last: a range check
 * written against `PROVEN_ERR_INVALID_FORMAT` silently stops covering the next code added.
 */
#define PROVEN_ERR_LAST PROVEN_ERR_CORRUPT

/**
 * @brief Every proven_err_t value is below this, in this version and every later one.
 *
 * A promise, not a measurement: codes 0x0000-0x0FFF belong to proven, and proven will never
 * define a code at or above 0x1000. A program that wants its own error codes can therefore
 * extend the space without remapping - a wider integer type that carries proven's values
 * unchanged and puts its own from PROVEN_ERR_RESERVED_END up - and a proven_err_t it receives
 * still means what proven says it means.
 */
#define PROVEN_ERR_RESERVED_END 0x1000

_Static_assert(PROVEN_ERR_LAST < PROVEN_ERR_RESERVED_END, "proven_err_t must stay below PROVEN_ERR_RESERVED_END");

/**
 * @brief Result wrapper for a proven_size_t.
 */
typedef struct {
    proven_err_t  err;
    proven_size_t value;
} proven_result_size_t;

#endif /* PROVEN_TYPES_H */
