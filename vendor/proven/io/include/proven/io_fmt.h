/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_IO_FMT_H
#define PROVEN_IO_FMT_H

#include "proven/sysio.h"
#include "proven/fmt.h"
#include "proven/scan.h"

// -------------------------------------------------------------
// Formatting straight into a writer
// -------------------------------------------------------------

/**
 * @brief Formats into a caller-supplied scratch buffer and writes it to `w`.
 *
 * This is the call that did not exist. The formatter's only sink was a
 * proven_u8str_t, so printing a formatted line to a file meant building a whole
 * heap string and dumping it - one malloc and one free per line, on the logging
 * path, which is the one place an allocation is least welcome: a program logging
 * its way out of an out-of-memory condition will fail to log it.
 *
 * @param scratch  memory YOU own. Nothing is allocated here.
 * @return PROVEN_ERR_OUT_OF_BOUNDS if the formatted text does not fit `scratch`;
 *         `required` says how much it would have needed. Nothing is written in that
 *         case - the write is atomic, so a reader never sees half a line.
 */
/*
 * MACRO SUPPORT for proven_fprint, proven_fprintln and proven_fwrite_fmt (RFC-0009 X-004).
 * Not a stable interface: the signature may change in any MINOR release. Call the macro.
 */
[[nodiscard]]
proven_fmt_result_t proven_fmt_to_writer_v2_impl(proven_writer_t w, proven_mem_mut_t scratch,
                                              const char *fmt, const proven_arg_t *args, proven_size_t args_count);

/**
 * @brief Format one line into a writer, using a 512-byte stack buffer. No allocation.
 * @note A line longer than 512 bytes returns PROVEN_ERR_OUT_OF_BOUNDS. Use
 *       proven_fwrite_fmt with a bigger buffer when you expect long lines.
 */
#define proven_fprint(w, fmt, ...) \
    proven_fmt_to_writer_v2_impl((w), (proven_mem_mut_t){ .ptr = (proven_byte_t[512]){0}, .size = 512 }, fmt, \
        ((const proven_arg_t[]){ proven_arg_none() __VA_OPT__(,) __VA_ARGS__ }), \
        (sizeof((proven_arg_t[]){ proven_arg_none() __VA_OPT__(,) __VA_ARGS__ }) / sizeof(proven_arg_t)))

/** @brief proven_fprint with a trailing newline. */
#define proven_fprintln(w, fmt, ...) \
    proven_fprint((w), fmt "\n" __VA_OPT__(,) __VA_ARGS__)

/** @brief proven_fprint with a scratch buffer you choose the size of. */
#define proven_fwrite_fmt(w, scratch, fmt, ...) \
    proven_fmt_to_writer_v2_impl((w), (scratch), fmt, \
        ((const proven_arg_t[]){ proven_arg_none() __VA_OPT__(,) __VA_ARGS__ }), \
        (sizeof((proven_arg_t[]){ proven_arg_none() __VA_OPT__(,) __VA_ARGS__ }) / sizeof(proven_arg_t)))

// -----------------------------------------------------------------------------
// Buffered Scanner for sysio (Safe for pipes/stdin)
// -----------------------------------------------------------------------------

/*
 * Two buffered readers, and which one you want.
 *
 * This header offers a buffered TOKEN scanner (below) and, above, a buffered LINE reader built
 * on stream.h. Having two is a fair thing to be suspicious of, so here is the distinction,
 * stated once:
 *
 *   - proven_sysio_lines_t / proven_sysio_read_line  -> you want LINES, or bytes.
 *     It is stream.h's reader, so it composes with everything else there. Reach for this by
 *     default; it is the one most programs want.
 *
 *   - proven_sysio_scanner_t / proven_sysio_scanner_scan  -> you want TYPED TOKENS.
 *     "{} {} {}" into an int, a double and a string view, out of a pipe, without ever
 *     committing a half-parsed value.
 *
 * They are not the same mechanism wearing two hats. A line reader looks for a delimiter; a
 * token scanner has to hand the raw bytes to a parser that may reject them, and then put the
 * stream back exactly as it was - it restores the cursor (and the file position, where the
 * source can seek) so a failed scan consumes nothing. A refill in the middle of a token has to
 * be undoable in a way that a refill in the middle of a line never does.
 *
 * They were not unified because unifying them would mean giving the line reader a rollback it
 * has no use for, or giving the scanner a hot path it cannot use - and because the scanner is
 * the more delicate of the two and is heavily tested where it is. Two mechanisms with two
 * jobs, said out loud, beats one mechanism pretending to have one job.
 */

/**
 * @brief Buffered scanner for system I/O, providing safe scanning for both
 * seekable and non-seekable streams (pipes, stdin).
 */
typedef struct {
    proven_file_t file;
    proven_allocator_t alloc;
    proven_u8 *buffer;
    proven_size_t capacity;
    proven_size_t cursor;
    proven_size_t length;
    bool eof;
    bool console;               /**< a Windows console: read as UTF-16, handed out as UTF-8 */
    proven_sysio_carry_t carry; /**< see proven_sysio_std_t; not for the caller to touch */
} proven_sysio_scanner_t;

/**
 * @brief Initializes a buffered sysio scanner.
 *
 * @note Size `buffer_capacity` for the longest TOKEN you expect. Whitespace in front of a
 *       token does not count: it is consumed before the scan proper, so a run of it longer
 *       than the buffer is not a problem. A token that does not fit is
 *       PROVEN_ERR_OUT_OF_BOUNDS, never a truncated value.
 * @note A failed scan restores every byte a scan could still read. It may consume the
 *       whitespace ahead of the token - no scan can address that whitespace anyway, and a
 *       scanner that could not drop it would be wedged forever by a whitespace run longer
 *       than its buffer.
 * @param scanner The scanner object to initialize.
 * @param file The file handle to read from.
 * @param alloc The allocator for the internal buffer. The allocator must satisfy
 *        the full proven_allocator_t contract.
 * @param buffer_capacity The size of the internal buffer (e.g., 4096).
 * @return PROVEN_ERR_INVALID_ARG for a null scanner, an invalid allocator, or a
 *         zero buffer size. On failure, the scanner is left zero-safe.
 */
[[nodiscard]] proven_err_t proven_sysio_scanner_init(proven_sysio_scanner_t *scanner, proven_file_t file, proven_allocator_t alloc, proven_size_t buffer_capacity);

/**
 * @brief Deinitializes the sysio scanner and frees its internal buffer.
 */
void proven_sysio_scanner_deinit(proven_sysio_scanner_t *scanner);

/**
 * @brief Low-level implementation for buffered scanning.
 *
 * The scanner refills and retries when a token reaches the end of the current
 * loaded fragment before EOF. If the source is exhausted, it returns EOF; if a
 * token cannot fit within the fixed buffer after refill, it returns
 * PROVEN_ERR_OUT_OF_BOUNDS and restores the scanner state and file position on
 * seekable inputs instead of accepting a truncated token.
 *
 * A successful string-view destination borrows the scanner's internal buffer.
 * The view remains valid only until the next scanner scan call or scanner
 * deinitialization, either of which may refill, compact, or free that buffer.
 */
/*
 * MACRO SUPPORT for proven_sysio_scanner_scan (RFC-0009 X-004).
 * Not a stable interface: the signature may change in any MINOR release. Call the macro.
 */
[[nodiscard]]
proven_err_t proven_sysio_scanner_scan_v2_impl(proven_sysio_scanner_t *scanner, const char *fmt, const proven_scan_arg_t *args, size_t args_count);

/**
 * @brief Type-safe formatted scanning using a buffered scanner.
 */
#define proven_sysio_scanner_scan(scanner, fmt, ...) \
    proven_sysio_scanner_scan_v2_impl(scanner, fmt, \
        ((proven_scan_arg_t[]){ proven_scan_arg_none() __VA_OPT__(,) __VA_ARGS__ }), \
        (sizeof((proven_scan_arg_t[]){ proven_scan_arg_none() __VA_OPT__(,) __VA_ARGS__ }) / sizeof(proven_scan_arg_t)))

// -----------------------------------------------------------------------------
// Type-Safe Printing Console macros
// -----------------------------------------------------------------------------

/* Deliberately not [[nodiscard]]: proven_print / proven_eprint expand to this
 * and are used as printf is - a failed write to a console is conventionally
 * ignored. The scan entry points above and below are annotated, because
 * dropping their error means reading data that was never parsed. */
/*
 * MACRO SUPPORT for proven_print, proven_println, proven_eprint and proven_eprintln (RFC-0009 X-004).
 * Not a stable interface: the signature may change in any MINOR release. Call the macro.
 */
proven_err_t proven_sysio_print_v2_impl(proven_file_t handle, const char *fmt, const proven_arg_t *args, size_t args_count);
/**
 * @brief Type-safe formatted scanning from a file descriptor.
 *
 * Reads at most one fixed-size chunk (4096 bytes). The helper is intended for
 * seekable inputs; if the handle cannot be rewound, it returns
 * PROVEN_ERR_UNSUPPORTED before consuming data. If the chunk fills before a
 * complete token is available, the function returns PROVEN_ERR_OUT_OF_BOUNDS
 * instead of accepting a silently truncated parse, and the file cursor is restored
 * to the start of the chunk.
 *
 * String-view destinations are not supported and return PROVEN_ERR_UNSUPPORTED
 * before any input is consumed. A scanned string view borrows the scanner input,
 * but this helper's input buffer is local to the call and cannot safely escape.
 * Use proven_sysio_scanner_t when the caller needs a borrowed string result; its
 * result remains valid only until the next scan call or scanner deinitialization.
 */
/*
 * MACRO SUPPORT for proven_scan_fmt_from_file and proven_scan_fmt_from_stdin (RFC-0009 X-004).
 * Not a stable interface: the signature may change in any MINOR release. Call the macro.
 */
[[nodiscard]]
proven_err_t proven_sysio_scan_chunk_v2_impl(proven_file_t handle, const char *fmt, const proven_scan_arg_t *args, size_t args_count);

/**
 * @brief Type-safe formatted printing to stdout.
 * Replacing printf(fmt, ...).
 */
#define proven_print(fmt, ...) \
    proven_sysio_print_v2_impl(proven_sysio_stdout(), fmt, \
        ((const proven_arg_t[]){ proven_arg_none() __VA_OPT__(,) __VA_ARGS__ }), \
        (sizeof((proven_arg_t[]){ proven_arg_none() __VA_OPT__(,) __VA_ARGS__ }) / sizeof(proven_arg_t)))

/**
 * @brief Type-safe formatted printing to stdout with a trailing newline.
 * Replacing printf(fmt "\n", ...).
 */
#define proven_println(fmt, ...) \
    proven_print(fmt "\n" __VA_OPT__(,) __VA_ARGS__)

/**
 * @brief Type-safe formatted printing to stderr.
 * Replacing fprintf(stderr, fmt, ...).
 */
#define proven_eprint(fmt, ...) \
    proven_sysio_print_v2_impl(proven_sysio_stderr(), fmt, \
        ((const proven_arg_t[]){ proven_arg_none() __VA_OPT__(,) __VA_ARGS__ }), \
        (sizeof((proven_arg_t[]){ proven_arg_none() __VA_OPT__(,) __VA_ARGS__ }) / sizeof(proven_arg_t)))

/**
 * @brief Type-safe formatted printing to stderr with a trailing newline.
 */
#define proven_eprintln(fmt, ...) \
    proven_eprint(fmt "\n" __VA_OPT__(,) __VA_ARGS__)

// -----------------------------------------------------------------------------
// Type-Safe Scanning Console macros
// -----------------------------------------------------------------------------

/**
 * @brief Type-safe formatting scanner from a file descriptor.
 */
#define proven_scan_fmt_from_file(file, fmt, ...) \
    proven_sysio_scan_chunk_v2_impl(file, fmt, \
        (proven_scan_arg_t[]){ proven_scan_arg_none() __VA_OPT__(,) __VA_ARGS__ }, \
        (sizeof((proven_scan_arg_t[]){ proven_scan_arg_none() __VA_OPT__(,) __VA_ARGS__ }) / sizeof(proven_scan_arg_t)))

/**
 * @brief Type-safe formatting scanner from standard input.
 */
#define proven_scan_fmt_from_stdin(fmt, ...) \
    proven_scan_fmt_from_file(proven_sysio_stdin(), fmt __VA_OPT__(,) __VA_ARGS__)


#endif /* PROVEN_IO_FMT_H */
