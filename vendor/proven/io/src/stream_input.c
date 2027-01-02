/* SPDX-License-Identifier: MIT */
#include "proven/stream.h"
#include "../../platform/proven_sys_mem.h"

/* --- buffering over another reader --------------------------------------- */

/* Pull more bytes in, compacting whatever has not been handed out yet to the front.
 * Returns false when the source is exhausted and nothing new arrived. */
static bool reader_buffered_fill(proven_reader_buffered_t *s) {
    if ((s->eof || s->err) && !s->has_peek) return false;

    if (s->cursor > 0) {
        proven_size_t keep = s->len - s->cursor;
        if (keep > 0) proven_sys_mem_move(s->buf.ptr, s->buf.ptr + s->cursor, keep);
        s->len = keep;
        s->cursor = 0;
    }
    if (s->len == s->buf.size) return false;   /* full, and nothing consumed */

    /* A byte the line reader looked ahead at belongs to the stream: put it back before asking
     * the source for more, or it is silently dropped. Re-inserting it is itself PROGRESS - the
     * buffer is now non-empty - which is why `made_progress` below tracks the buffer, not just
     * what the source hands over. */
    bool reinserted_peek = false;
    if (s->has_peek) {
        s->buf.ptr[s->len++] = s->peek;
        s->has_peek = false;
        reinserted_peek = true;
        if (s->len == s->buf.size || s->eof || s->err) return true;
    }

    proven_mem_mut_t space = { .ptr = s->buf.ptr + s->len, .size = s->buf.size - s->len };
    proven_result_size_t r = proven_reader_read(s->inner, space);
    if (r.err == PROVEN_ERR_EOF || (proven_is_ok(r.err) && r.value == 0)) {
        /* An EOF may still carry bytes - proven_sys_io_read_all returns {EOF, N} with N
         * nonzero, and any reader a caller writes may do the same. Dropping them here made
         * the last line of a file disappear whenever the source reported its end and its
         * final bytes in the same breath, and it made this reader disagree with the
         * buffered scanner in the same library, which honours that shape. */
        s->len += r.value;
        s->eof = true;
        /* True if the buffer gained a byte this call - from the source OR from a re-inserted
         * peek. Returning `r.value > 0` alone stranded the peek byte: at EOF the source
         * contributes nothing, so a caller reading raw bytes after a too-long line got a
         * spurious EOF with the peeked byte still unread, and a read-to-EOF loop never came
         * back for it. */
        return r.value > 0 || reinserted_peek;
    }
    if (!proven_is_ok(r.err)) {
        /*
         * An I/O failure is NOT end of input, and reporting it as one is how a disk
         * error that truncated a file becomes indistinguishable from a complete file:
         * the caller reads two lines, gets EOF, and believes it has the whole thing.
         *
         * Remember the failure so every subsequent call reports it instead.
         */
        s->err = r.err;
        s->len += r.value;
        return r.value != 0 || reinserted_peek;
    }
    s->len += r.value;
    return true;
}

proven_result_size_t proven_buffered_read(proven_reader_buffered_t *s, proven_mem_mut_t dest) {
    proven_result_size_t res = {0};
    if (!s || !s->buf.ptr || (dest.size && !dest.ptr)) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    if (!dest.size) return res;

    if (s->cursor == s->len && !reader_buffered_fill(s)) {
        res.err = proven_is_ok(s->err) ? PROVEN_ERR_EOF : s->err;
        return res;
    }

    proven_size_t have = s->len - s->cursor;
    proven_size_t n = have < dest.size ? have : dest.size;
    proven_sys_mem_copy(dest.ptr, s->buf.ptr + s->cursor, n);
    s->cursor += n;
    s->scanned = s->scanned > n ? s->scanned - n : 0;   /* still relative to the cursor */
    res.err = PROVEN_OK;
    res.value = n;
    return res;
}

static proven_result_size_t reader_buffered_read(void *ctx, proven_mem_mut_t dest) {
    return proven_buffered_read(ctx, dest);
}

proven_reader_t proven_reader_buffered(proven_reader_buffered_t *state, proven_reader_t inner, proven_mem_mut_t buf) {
    if (!state || !buf.ptr || buf.size == 0 || !proven_reader_is_valid(inner)) {
        return (proven_reader_t){0};
    }
    state->inner = inner;
    state->buf = buf;
    state->len = 0;
    state->cursor = 0;
    state->eof = false;
    state->err = PROVEN_OK;
    state->peek = 0;
    state->has_peek = false;   /* a stack-declared state holds garbage here otherwise */
    state->scanned = 0;
    return (proven_reader_t){ .ctx = state, .read_fn = reader_buffered_read };
}

proven_result_u8str_view_t proven_reader_read_line(proven_reader_buffered_t *s) {
    proven_result_u8str_view_t res = {0};
    if (!s || !s->buf.ptr) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }

    for (;;) {
        /* Is there a newline in what we already hold? Search only the bytes not searched
         * before (RFC-0009 P-104): the byte loop restarted at the cursor after every refill,
         * so a 16 KB line arriving a byte at a time cost 4.8 us per byte. */
        proven_size_t from = s->cursor + s->scanned;
        if (from > s->len) from = s->len;   /* a caller-zeroed or older state */
        const proven_byte_t *nl = (const proven_byte_t *)proven_sys_mem_chr(s->buf.ptr + from, '\n', s->len - from);
        if (nl) {
            proven_size_t i = (proven_size_t)(nl - s->buf.ptr);
            proven_size_t end = i;
            if (end > s->cursor && s->buf.ptr[end - 1] == (proven_byte_t)'\r') --end;

            res.err = PROVEN_OK;
            res.val = (proven_u8str_view_t){ .ptr = s->buf.ptr + s->cursor, .size = end - s->cursor };
            s->cursor = i + 1;   /* step over the newline */
            s->scanned = 0;
            return res;
        }
        s->scanned = s->len - s->cursor;   /* all of it searched; compaction keeps this valid */

        /* No newline yet.
         *
         * Ask FIRST whether the buffer is simply full, because reader_buffered_fill
         * cannot tell us apart from a source that ended: it returns false for both.
         * Confusing the two is how a too-long line gets handed back truncated - as a
         * successful read of a line that was never a line - which is a corruption the
         * caller has no way to detect.
         *
         * cursor == 0 after a compaction means everything held is one unterminated
         * line, and there is nowhere left to put more of it. */
        if (s->err) {
            res.err = s->err;
            return res;
        }
        if (s->cursor == 0 && s->len == s->buf.size) {
            /*
             * The buffer is full and holds no newline. That does NOT yet mean the line is too
             * long. It means one of three things, and only one of them is an error:
             *
             *   - the next byte is a newline     -> the line is EXACTLY buffer-sized, and done;
             *   - the source has ended           -> what we hold IS the file's final line;
             *   - the next byte is anything else -> the line really is longer than the buffer.
             *
             * Answering "too long" without looking cost real data: a 4-byte file with no
             * trailing newline, read through a 4-byte buffer, came back OUT_OF_BOUNDS with its
             * entire contents unreachable. One byte of lookahead tells the three apart, and it
             * makes the documented rule - only a LONGER line is an error - the rule that is
             * actually enforced.
             */
            proven_byte_t probe = 0;
            proven_result_size_t pr = { .err = PROVEN_OK, .value = 0 };

            if (s->has_peek) {
                probe = s->peek;
                pr.value = 1;
            } else if (s->eof) {
                pr.value = 0;   /* already known to be exhausted */
            } else {
                pr = proven_reader_read(s->inner, (proven_mem_mut_t){ .ptr = &probe, .size = 1 });
                if (pr.err == PROVEN_ERR_EOF && pr.value == 0) s->eof = true;
            }

            if (pr.err == PROVEN_ERR_EOF) s->eof = true;
            if (pr.err && pr.err != PROVEN_ERR_EOF) s->err = pr.err;
            if (s->err && (!pr.value || probe != (proven_byte_t)'\n')) {
                if (pr.value) { s->peek = probe; s->has_peek = true; }
                /* The source broke. What we hold is a fragment, not a line. */
                s->err = pr.err;
                res.err = pr.err;
                return res;
            }

            if (pr.value == 0) {
                /* The source has ended: the full buffer is the final, unterminated line. */
                s->eof = true;
                res.err = PROVEN_OK;
                res.val = (proven_u8str_view_t){ .ptr = s->buf.ptr, .size = s->len };
                s->cursor = s->len;
                s->scanned = 0;
                return res;
            }

            if (probe == (proven_byte_t)'\n') {
                /* The line is exactly buffer-sized and properly terminated. */
                proven_size_t end = s->len;
                if (end > 0 && s->buf.ptr[end - 1] == (proven_byte_t)'\r') --end;

                res.err = PROVEN_OK;
                res.val = (proven_u8str_view_t){ .ptr = s->buf.ptr, .size = end };
                s->cursor = s->len;   /* the newline itself is consumed, not stored */
                s->scanned = 0;
                s->has_peek = false;
                return res;
            }

            /* The line really is longer than the buffer. Keep the byte we looked at - it is
             * part of the stream, and dropping it would corrupt whatever comes next. */
            s->peek = probe;
            s->has_peek = true;
            res.err = PROVEN_ERR_OUT_OF_BOUNDS;
            return res;
        }

        if (!reader_buffered_fill(s)) {
            /* The source really is exhausted. A final line with no trailing newline
             * is still a line - dropping it is how the last record of a file goes
             * missing. */
            /* If the source BROKE rather than ended, say so - what we hold is a
             * fragment of a line, not a line. */
            if (!proven_is_ok(s->err)) {
                res.err = s->err;
                return res;
            }
            if (s->cursor < s->len) {
                res.err = PROVEN_OK;
                res.val = (proven_u8str_view_t){ .ptr = s->buf.ptr + s->cursor, .size = s->len - s->cursor };
                s->cursor = s->len;
                s->scanned = 0;
                return res;
            }
            res.err = PROVEN_ERR_EOF;
            return res;
        }
    }
}
