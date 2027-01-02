/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_STREAM_H
#define PROVEN_STREAM_H

#include "proven/types.h"
#include "proven/error.h"
#include "proven/memory.h"
#include "proven/u8str.h"
#include "proven/allocator.h"
#include "proven/fs.h"
#include "proven/utf.h"
#include "proven/byte_io.h"

/**
 * @file stream.h
 * @brief Byte sinks and byte sources, behind one interface each.
 *
 * Before this existed, the library had four unrelated ways to move bytes: the
 * formatter could only write into a proven_u8str_t, a file was a proven_file_t,
 * the in-memory scanner read a proven_u8str_view_t, and the file scanner read a
 * proven_sysio_scanner_t. Four types, four function families, no common interface.
 * So you could not write one `serialize(writer, value)` that worked over both
 * memory and a file, and you could not format into a file at all - printing to one
 * meant building a whole heap string first and dumping it.
 *
 * A writer is a sink. A reader is a source. Both are small vtables passed by value,
 * exactly like proven_allocator_t, and for the same reason: the caller decides where
 * the bytes go and where they come from, and nothing is hidden.
 *
 * @note **Buffering uses memory YOU supply.** proven_writer_buffered takes a
 *       proven_mem_mut_t, the way proven_arena_create does. This library has no
 *       hidden global state and no allocation it did not ask you for - a logging
 *       path that mallocs is a logging path that fails when you most need it.
 */

// -------------------------------------------------------------
// Writer
// -------------------------------------------------------------

/** @brief Write a string view. */
[[nodiscard]]
proven_err_t proven_writer_write_str(proven_writer_t w, proven_u8str_view_t view);

/**
 * @brief A writer over an open file. Unbuffered: every write is a write syscall.
 */
[[nodiscard]]
proven_writer_t proven_writer_from_file(proven_file_t *file);

typedef struct {
    proven_u8str_t    *str;
    proven_allocator_t alloc;

    /**
     * @brief Once this writer has failed, it stays failed. See proven_writer_buffered_t::err.
     *
     * An allocation failure mid-render leaves the string holding a PREFIX of the output -
     * valid and missing its end. `flush` used to answer PROVEN_OK on it, so a
     * caller who renders and then checks the flush was told a truncated document was whole.
     */
    proven_err_t err;
} proven_writer_u8str_t;

/**
 * @brief A writer that appends to an owned string, growing it.
 *
 * @note `state`, `str` and the allocator must all outlive the writer. Every writer
 *       that needs context takes a caller-owned state object - the library does not
 *       allocate one behind your back.
 */
[[nodiscard]]
proven_writer_t proven_writer_from_u8str(proven_writer_u8str_t *state, proven_u8str_t *str, proven_allocator_t alloc);

typedef struct {
    proven_mem_mut_t buf;
    proven_size_t    len;
    bool             overflowed;
} proven_writer_buf_t;

/**
 * @brief A writer over a fixed caller-owned buffer. Allocates nothing, ever.
 *
 * @note Overflow is refused, not truncated: once the buffer is full, further writes
 *       return PROVEN_ERR_OUT_OF_BOUNDS and `state->overflowed` is set. A sink that
 *       silently drops the end of your data is worse than one that says it cannot.
 */
[[nodiscard]]
proven_writer_t proven_writer_from_buffer(proven_writer_buf_t *state);

typedef struct {
    proven_writer_t  inner;
    proven_mem_mut_t buf;
    proven_size_t    len;

    /**
     * @brief Once this writer has failed, it stays failed.
     *
     * A buffered writer that has lost bytes cannot honestly continue: the byte stream it
     * was producing now has a hole in it, and the receiver has no way to see that. So the
     * failure is remembered, and every later write and flush returns it.
     *
     * Without this, `flush` answered PROVEN_OK after a write had already failed - there
     * was nothing left in the buffer, so there was nothing to fail on - and the very
     * common shape "write, write, write, check the flush" reported success on a stream
     * that was missing 10,000 bytes. A full disk is not an exotic condition.
     *
     * There is no clear() and no reset. If you have a recovery story, it involves a new
     * writer over a new sink, not pretending this one is fine.
     */
    proven_err_t err;
} proven_writer_buffered_t;

/* Reader state carries the error that ended it, because "the input stopped" and "the
 * input broke" are not the same fact. */

/**
 * @brief Wraps a writer so that small writes accumulate before reaching it.
 *
 * This is what turns ten thousand one-line writes into a handful of syscalls.
 *
 * @note The backing memory is yours, and so is the lifetime: **you must flush before
 *       the buffer or the inner writer goes away**, or you lose whatever was still
 *       held. There is no destructor to do it for you, because there is no hidden
 *       state for one to run in.
 */
[[nodiscard]]
proven_writer_t proven_writer_buffered(proven_writer_buffered_t *state, proven_writer_t inner, proven_mem_mut_t buf);

/* Direct operation on the initialized state. The caller's range must be
 * disjoint from the buffer. Only refill or drain invokes the inner device. */
[[nodiscard]] proven_result_size_t proven_buffered_write(proven_writer_buffered_t *s, proven_mem_view_t chunk);

/** @brief A reader over an open file. */
[[nodiscard]]
proven_reader_t proven_reader_from_file(proven_file_t *file);

typedef struct {
    proven_u8str_view_t view;
    proven_size_t       cursor;
} proven_reader_view_t;

/** @brief A reader over bytes you already have. */
[[nodiscard]]
proven_reader_t proven_reader_from_view(proven_reader_view_t *state, proven_u8str_view_t view);

typedef struct {
    proven_reader_t  inner;
    proven_mem_mut_t buf;
    proven_size_t    len;      /* bytes currently held */
    proven_size_t    cursor;   /* how far into them we have read */
    bool             eof;
    proven_err_t     err;      /* the failure that stopped the source, if any */

    /* One byte of lookahead. A full buffer with no newline in it does not mean the line is too
     * long - the next byte may be the newline that ends it, or the source may have ended, in
     * which case what is held IS the final line. Both of those FIT, and neither can be told
     * from a genuinely over-long line without looking at one more byte. */
    proven_byte_t    peek;
    bool             has_peek;

    /* How many bytes after `cursor` the line reader has already searched without finding a
     * newline. A refill appends; the search resumes here instead of from `cursor`, so a long
     * line arriving a byte at a time is scanned once, not once per arrival. */
    proven_size_t    scanned;
} proven_reader_buffered_t;

/**
 * @brief Wraps a reader so that reads come from a buffer you supply.
 *
 * @note Required for proven_reader_read_line: a line reader has to be able to look
 *       ahead for the newline, which means holding bytes it has not handed out yet.
 */
[[nodiscard]]
proven_reader_t proven_reader_buffered(proven_reader_buffered_t *state, proven_reader_t inner, proven_mem_mut_t buf);

/* Direct operation on the initialized state. The caller's range must be
 * disjoint from the buffer. Only refill or drain invokes the inner device. */
[[nodiscard]] proven_result_size_t proven_buffered_read(proven_reader_buffered_t *s, proven_mem_mut_t dest);

/**
 * @brief Reads one line, without the newline.
 *
 * There was no way to do this. The only route was proven_fs_read_all_u8str - the
 * whole file into memory - and then splitting on '\n' by hand, which is unusable for
 * a file bigger than memory and absurd for a log tail.
 *
 * @param state  a buffered reader's state; the returned view points INTO its buffer.
 * @return the line, or PROVEN_ERR_EOF when there is nothing left.
 *
 * @note The view is only valid until the next call. Copy it if it must outlive that.
 * @note A final line with no trailing newline is still returned.
 * @note A line longer than the buffer is PROVEN_ERR_OUT_OF_BOUNDS, not a silently
 *       truncated line. The buffer is yours; size it for the input you expect. A line that
 *       exactly FILLS the buffer is a line, not an error - the newline that ends it does not
 *       have to fit too, and neither does a final line that has no newline at all. (It used to
 *       be refused, which made a 4-byte file read through a 4-byte buffer unreachable.)
 * @note After an OUT_OF_BOUNDS the reader stays wedged on that line: there is no resync, and
 *       every later call returns the same error. A line you cannot hold is not a line you can
 *       skip past without deciding what to do with the bytes.
 * @note "\r\n" is handled: the '\r' is not part of the line.
 */
[[nodiscard]]
proven_result_u8str_view_t proven_reader_read_line(proven_reader_buffered_t *state);

// -------------------------------------------------------------
// UTF-16 text: writing it out, reading it back
// -------------------------------------------------------------

#ifndef PROVEN_NO_U16STR

/**
 * @brief Write UTF-16 text to any writer, as the bytes of `enc`.
 *
 * PROVEN_TEXT_UTF8 is what a u16 string should become almost everywhere - a file another
 * program reads, a pipe, a log. PROVEN_TEXT_UTF16LE / _UTF16BE write the code units in that
 * byte order, for a consumer that wants UTF-16 bytes. No byte order mark is written; call
 * proven_writer_write_bom first if the consumer needs one.
 *
 * @return PROVEN_ERR_INVALID_ENCODING for an unpaired surrogate - checked over the whole text
 *         before anything is written, so malformed text writes nothing.
 *         PROVEN_ERR_INVALID_ARG for PROVEN_TEXT_AUTO, which only a reader can resolve.
 * @note As with proven_writer_write, a failure of the writer itself can leave part of the
 *       text written.
 * @note A surrogate pair split across two calls is two malformed texts. Keep a pair together.
 */
[[nodiscard]]
proven_err_t proven_writer_write_u16(proven_writer_t w, proven_u16str_view_t text, proven_text_encoding_t enc);

/**
 * @brief Write the byte order mark for `enc`: EF BB BF, FF FE, or FE FF.
 * @note Only on request. A UTF-8 BOM in particular is unwanted by most consumers of UTF-8.
 */
[[nodiscard]]
proven_err_t proven_writer_write_bom(proven_writer_t w, proven_text_encoding_t enc);

/**
 * @brief Reads text in any of the three encodings as UTF-16, a line or a chunk at a time.
 *
 * The line buffer is yours, in code units. The raw bytes are staged in the struct itself, so
 * nothing is allocated. A character split across two reads of the source is carried, not
 * refused - that is what the incomplete/malformed distinction in utf.h is for.
 *
 * Strict: malformed input stops the reader with PROVEN_ERR_INVALID_ENCODING - after the valid
 * text before it has been delivered - and every later call returns the same error. So does a
 * source that ends part-way through a character.
 *
 * @warning Do not copy or move it once initialised if `inner` points into its neighbour
 *          (the sysio wrapper below re-binds it for you).
 */
typedef struct {
    proven_reader_t        inner;
    proven_text_encoding_t enc;          /**< Resolved from the BOM when opened as AUTO. */
    proven_u16            *buf;
    proven_size_t          cap;          /**< in code units */
    proven_size_t          len;          /**< units decoded and held */
    proven_size_t          cursor;       /**< units already handed out */
    proven_byte_t          raw[1024];    /**< bytes read from `inner`; raw[raw_pos..raw_len) not yet decoded */
    proven_size_t          raw_pos;
    proven_size_t          raw_len;
    proven_u16             peek[2];      /**< one character of lookahead for a full buffer */
    proven_size_t          peek_len;
    bool                   bom_checked;
    bool                   eof;
    proven_err_t           err;          /**< the failure that stopped the reader, if any */
} proven_u16_reader_t;

/**
 * @brief Read `inner` as `enc` through the caller's buffer of `cap` code units.
 *
 * With PROVEN_TEXT_AUTO a leading byte order mark picks the encoding and is consumed; without
 * one the text is UTF-8. With an explicit encoding nothing is sniffed and a BOM, if present,
 * is delivered as the character U+FEFF.
 *
 * @return PROVEN_ERR_INVALID_ARG for a null state, an invalid reader, or `cap` below 2 (a
 *         surrogate pair must fit).
 */
[[nodiscard]]
proven_err_t proven_u16_reader_init(proven_u16_reader_t *st, proven_reader_t inner, proven_text_encoding_t enc,
                                    proven_u16 *buf, proven_size_t cap);

/**
 * @brief The next line as UTF-16, without its newline. PROVEN_ERR_EOF when the text is done.
 *
 * Same rules as proven_reader_read_line: the view points into the caller's buffer and lasts
 * until the next call; "\r\n" loses its '\r'; a final line with no newline is still a line; a
 * line longer than the buffer is PROVEN_ERR_OUT_OF_BOUNDS and the reader stays on it.
 */
[[nodiscard]]
proven_result_u16str_view_t proven_u16_reader_read_line(proven_u16_reader_t *st);

/**
 * @brief Up to `cap` code units of text, whatever lines they belong to. PROVEN_ERR_EOF at the end.
 *
 * Never splits a surrogate pair across two calls, which is why `cap` must be at least 2.
 * Units a previous read_line already buffered come first, so the two calls can be mixed.
 */
[[nodiscard]]
proven_result_size_t proven_u16_reader_read(proven_u16_reader_t *st, proven_u16 *dest, proven_size_t cap);

#endif /* PROVEN_NO_U16STR */


#endif
