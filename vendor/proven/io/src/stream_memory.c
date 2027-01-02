/* SPDX-License-Identifier: MIT */
#include "proven/stream.h"
#include "../../platform/proven_sys_mem.h"

/* --- a fixed buffer ---------------------------------------------------- */

static proven_result_size_t writer_buf_write(void *ctx, proven_mem_view_t chunk) {
    proven_result_size_t res = {0};
    proven_writer_buf_t *s = (proven_writer_buf_t *)ctx;
    if (!s || !s->buf.ptr) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }

    if (s->overflowed) {
        /* Something has already been dropped. A shorter chunk that happens to fit would
         * land AFTER the hole, producing a buffer that looks like valid output and is
         * missing a piece in the middle - which nobody downstream can detect. */
        res.err = PROVEN_ERR_OUT_OF_BOUNDS;
        return res;
    }

    if (chunk.size > s->buf.size - s->len) {
        /* Refuse rather than truncate. A sink that silently drops the end of your
         * data is worse than one that says it cannot take it. Nothing is written, so
         * nothing is reported written. */
        s->overflowed = true;
        res.err = PROVEN_ERR_OUT_OF_BOUNDS;
        return res;
    }
    proven_sys_mem_copy(s->buf.ptr + s->len, chunk.ptr, chunk.size);
    s->len += chunk.size;
    res.err = PROVEN_OK;
    res.value = chunk.size;
    return res;
}

/*
 * A fixed-buffer writer that has overflowed has DROPPED data, and it must not answer a
 * flush with PROVEN_OK. There is nothing to push out - the whole point of this writer is
 * that there is no sink behind it - but "did everything I was given get through?" is the
 * question a caller asks a flush, and the honest answer here is no.
 *
 * Without this, "render, render, render, check the flush" - the shape every caller uses -
 * reported success on a buffer that had refused half the output. The write that overflowed
 * did return PROVEN_ERR_OUT_OF_BOUNDS, but a caller who checks only at the end never saw it.
 */
static proven_err_t writer_buf_flush(void *ctx) {
    proven_writer_buf_t *s = (proven_writer_buf_t *)ctx;
    if (!s) return PROVEN_ERR_INVALID_ARG;
    return s->overflowed ? PROVEN_ERR_OUT_OF_BOUNDS : PROVEN_OK;
}

proven_writer_t proven_writer_from_buffer(proven_writer_buf_t *state) {
    if (!state || !state->buf.ptr) return (proven_writer_t){0};
    return (proven_writer_t){ .ctx = state, .write_fn = writer_buf_write, .flush_fn = writer_buf_flush };
}

/* --- bytes you already have --------------------------------------------- */

static proven_result_size_t reader_view_read(void *ctx, proven_mem_mut_t dest) {
    proven_result_size_t res = {0};
    proven_reader_view_t *s = (proven_reader_view_t *)ctx;
    if (!s) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    proven_size_t left = s->view.size - s->cursor;
    if (left == 0) {
        res.err = PROVEN_ERR_EOF;
        return res;
    }
    proven_size_t n = left < dest.size ? left : dest.size;
    proven_sys_mem_copy(dest.ptr, s->view.ptr + s->cursor, n);
    s->cursor += n;
    res.err = PROVEN_OK;
    res.value = n;
    return res;
}

proven_reader_t proven_reader_from_view(proven_reader_view_t *state, proven_u8str_view_t view) {
    if (!state) return (proven_reader_t){0};
    if (view.size > 0 && !view.ptr) {
        view = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)0, .size = 0 };
    }
    state->view = view;
    state->cursor = 0;
    return (proven_reader_t){ .ctx = state, .read_fn = reader_view_read };
}

proven_err_t proven_writer_write_str(proven_writer_t w, proven_u8str_view_t view) {
    return proven_writer_write(w, proven_mem_view_from_u8(view));
}
