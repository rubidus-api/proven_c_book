/* SPDX-License-Identifier: MIT */
#include "proven/byte_io.h"

// -------------------------------------------------------------
// Writer
// -------------------------------------------------------------

proven_result_size_t proven_writer_write_partial(proven_writer_t w, proven_mem_view_t chunk) {
    proven_result_size_t res = {0};
    if (!proven_writer_is_valid(w)) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    if (chunk.size == 0) return res;   /* OK, zero bytes */
    if (!chunk.ptr) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    res = w.write_fn(w.ctx, chunk);
    if (res.value > chunk.size) return (proven_result_size_t){ .err = PROVEN_ERR_INVALID_STATE };
    if (!res.err && !res.value) res.err = PROVEN_ERR_IO;
    return res;
}

proven_err_t proven_writer_write(proven_writer_t w, proven_mem_view_t chunk) {
    if (!proven_writer_is_valid(w) || (chunk.size && !chunk.ptr)) return PROVEN_ERR_INVALID_ARG;
    proven_size_t done = 0;
    while (done < chunk.size) {
        proven_mem_view_t rest = { .ptr = chunk.ptr + done, .size = chunk.size - done };
        proven_result_size_t r = proven_writer_write_partial(w, rest);
        if (!proven_is_ok(r.err)) return r.err;
        if (r.value == 0) return PROVEN_ERR_IO;   /* no progress: a sink that will never take it */
        done += r.value;
    }
    return PROVEN_OK;
}

proven_err_t proven_writer_flush(proven_writer_t w) {
    if (!proven_writer_is_valid(w)) return PROVEN_ERR_INVALID_ARG;
    if (!w.flush_fn) return PROVEN_OK;   /* nothing is held back */
    return w.flush_fn(w.ctx);
}

proven_result_size_t proven_reader_read(proven_reader_t r, proven_mem_mut_t dest) {
    proven_result_size_t res = {0};
    if (!proven_reader_is_valid(r)) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    if (dest.size == 0) return res;   /* OK, zero bytes */
    if (!dest.ptr) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    res = r.read_fn(r.ctx, dest);
    if (res.value > dest.size) return (proven_result_size_t){ .err = PROVEN_ERR_INVALID_STATE };
    if (!res.err && !res.value) res.err = PROVEN_ERR_IO;
    return res;
}
