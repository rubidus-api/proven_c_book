/* SPDX-License-Identifier: MIT */
#include "proven/stream.h"
#include "../../platform/proven_sys_mem.h"

/* --- buffering over another writer -------------------------------------- */

/*
 * Send the buffer to the inner writer, WITHOUT flushing the inner writer. A drain because the
 * buffer is full is not a flush anyone asked for: calling the inner flush there told a console
 * writer its text had ended at an arbitrary byte, and cost a stacked buffered writer a drain of
 * its own on every one of ours.
 */
static proven_err_t writer_buffered_drain(proven_writer_buffered_t *s) {
    /* A writer that has already lost bytes cannot report success, whatever it does now.
     * The stream it was producing has a hole in it and the receiver cannot see that. */
    if (!proven_is_ok(s->err)) return s->err;

    if (s->len == 0) return PROVEN_OK;

    /*
     * Drop exactly what went out, and keep exactly what did not.
     *
     * This used to hand the whole buffer to a writer that promised all-or-nothing and,
     * on failure, keep all of it - reasoning that a failed flush must not discard
     * bytes. But a write to a pipe or a full disk really does put some bytes out and
     * THEN fail, so the next flush re-sent the whole buffer: a 6000-byte payload
     * arrived as 10,096 bytes with the first 4096 duplicated. The receiver cannot
     * detect that. Losing data is bad; silently doubling it is worse.
     */
    proven_size_t sent = 0;
    while (sent < s->len) {
        proven_mem_view_t rest = { .ptr = s->buf.ptr + sent, .size = s->len - sent };
        proven_result_size_t r = proven_writer_write_partial(s->inner, rest);
        sent += r.value;

        if (!proven_is_ok(r.err) || (r.value == 0 && rest.size > 0)) {
            /* Keep the unsent tail, and only that. */
            proven_size_t keep = s->len - sent;
            if (keep > 0 && sent > 0) proven_sys_mem_move(s->buf.ptr, s->buf.ptr + sent, keep);
            s->len = keep;
            s->err = proven_is_ok(r.err) ? PROVEN_ERR_IO : r.err;
            return s->err;
        }
    }

    s->len = 0;
    return PROVEN_OK;
}

static proven_err_t writer_buffered_flush(void *ctx) {
    proven_writer_buffered_t *s = (proven_writer_buffered_t *)ctx;
    if (!s) return PROVEN_ERR_INVALID_ARG;
    proven_err_t e = writer_buffered_drain(s);
    if (!proven_is_ok(e)) return e;
    s->err = proven_writer_flush(s->inner);
    return s->err;
}

proven_result_size_t proven_buffered_write(proven_writer_buffered_t *s, proven_mem_view_t chunk) {
    proven_result_size_t res = {0};
    if (!s || !s->buf.ptr || (chunk.size && !chunk.ptr)) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    if (!chunk.size) return res;
    if (!proven_is_ok(s->err)) {
        res.err = s->err;   /* the stream already has a hole in it */
        return res;
    }

    /* A chunk bigger than the whole buffer is passed straight through: buffering it
     * would mean either failing or splitting it, and neither helps anyone. */
    if (chunk.size >= s->buf.size) {
        res.err = writer_buffered_drain(s);
        if (!proven_is_ok(res.err)) return res;
        res = proven_writer_write_partial(s->inner, chunk);
        if (!proven_is_ok(res.err)) {
            s->err = res.err;
        } else if (res.value == 0 && chunk.size > 0) {
            /* The sink took nothing and reported no error: it has stalled. The all-or-
             * nothing wrapper turns that into PROVEN_ERR_IO for the caller, and this
             * writer must remember it - the flush path already treats {OK, 0} as a
             * failure, and the two used to disagree. Without this the writer went on
             * accepting writes, and the receiver got a stream with a hole in it. */
            s->err = PROVEN_ERR_IO;
            res.err = PROVEN_ERR_IO;
        }
        return res;
    }

    if (chunk.size > s->buf.size - s->len) {
        res.err = writer_buffered_drain(s);
        if (!proven_is_ok(res.err)) return res;
    }

    proven_sys_mem_copy(s->buf.ptr + s->len, chunk.ptr, chunk.size);
    s->len += chunk.size;
    res.err = PROVEN_OK;
    res.value = chunk.size;
    return res;
}

static proven_result_size_t writer_buffered_write(void *ctx, proven_mem_view_t chunk) {
    return proven_buffered_write(ctx, chunk);
}

proven_writer_t proven_writer_buffered(proven_writer_buffered_t *state, proven_writer_t inner, proven_mem_mut_t buf) {
    if (!state || !buf.ptr || buf.size == 0 || !proven_writer_is_valid(inner)) {
        return (proven_writer_t){0};
    }
    state->inner = inner;
    state->buf = buf;
    state->len = 0;
    state->err = PROVEN_OK;
    return (proven_writer_t){ .ctx = state, .write_fn = writer_buffered_write, .flush_fn = writer_buffered_flush };
}
