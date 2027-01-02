/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_BYTE_IO_H
#define PROVEN_BYTE_IO_H

#include "proven/memory.h"

/**
 * @brief A byte sink.
 *
 * `write_fn` writes what it can and **reports how much went out**, even when it then
 * fails. That count is not a nicety - it is what makes a failed write recoverable.
 *
 * The first version of this interface said "write_fn must consume the whole chunk or
 * fail", which sounds tidier and is a lie a file cannot tell: a write to a pipe or a
 * full disk really does put some bytes out and then fail. A buffered writer built on
 * the tidy contract kept its whole buffer on failure and re-sent it on the next
 * flush, so a 6000-byte payload arrived as 10,096 bytes with the first 4096
 * DUPLICATED. Losing data is bad; silently doubling it is worse, because the receiver
 * cannot tell.
 *
 * `flush_fn` may be NULL, which means the writer holds nothing back.
 */
typedef struct {
    void *ctx;
    proven_result_size_t (*write_fn)(void *ctx, proven_mem_view_t chunk);
    proven_err_t (*flush_fn)(void *ctx);
} proven_writer_t;

[[nodiscard]]
static inline bool proven_writer_is_valid(proven_writer_t w) {
    return w.write_fn != (void *)0;
}

/**
 * @brief Write a whole chunk, retrying across short writes.
 * @note On failure, some of the chunk may already have gone out. There is no way for
 *       any sink to promise otherwise. Use proven_writer_write_partial if you need to
 *       know how much.
 */
[[nodiscard]]
proven_err_t proven_writer_write(proven_writer_t w, proven_mem_view_t chunk);

/** @brief Write what the sink will take, and report how much that was. */
[[nodiscard]]
proven_result_size_t proven_writer_write_partial(proven_writer_t w, proven_mem_view_t chunk);

/**
 * @brief Push whatever the writer is holding to the thing behind it.
 *
 * @note This is not durability. A buffered writer over a file flushes its buffer
 *       into the file; getting the file onto the disk is proven_fs_sync.
 */
[[nodiscard]]
proven_err_t proven_writer_flush(proven_writer_t w);

// -------------------------------------------------------------
// Reader
// -------------------------------------------------------------

/**
 * @brief A byte source.
 *
 * `read_fn` fills as much of `dest` as it can. End of input is
 * `PROVEN_ERR_EOF` - never a zero-byte success, because "I read nothing and
 * everything is fine" is the shape of a loop that never terminates.
 *
 * @note An I/O failure is **not** end of input, and must never be reported as one. A
 *       disk error that truncated a file would then be indistinguishable from a
 *       complete file, and the caller would believe it had read everything.
 */
typedef struct {
    void *ctx;
    proven_result_size_t (*read_fn)(void *ctx, proven_mem_mut_t dest);
} proven_reader_t;

[[nodiscard]]
static inline bool proven_reader_is_valid(proven_reader_t r) {
    return r.read_fn != (void *)0;
}

/** @brief Read up to `dest.size` bytes. PROVEN_ERR_EOF at end of input. */
[[nodiscard]]
proven_result_size_t proven_reader_read(proven_reader_t r, proven_mem_mut_t dest);


#endif /* PROVEN_BYTE_IO_H */
