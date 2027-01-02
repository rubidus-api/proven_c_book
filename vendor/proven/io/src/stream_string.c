/* SPDX-License-Identifier: MIT */
#include "proven/stream.h"
#include "../../platform/proven_sys_mem.h"

/* --- an owned string --------------------------------------------------- */

static proven_result_size_t writer_u8str_write(void *ctx, proven_mem_view_t chunk) {
    proven_result_size_t res = {0};
    proven_writer_u8str_t *s = (proven_writer_u8str_t *)ctx;
    if (!s || !s->str) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    if (!proven_is_ok(s->err)) {
        /* A chunk is already missing from the middle of this document. Appending more
         * would produce a string that reads as complete output and is not. */
        res.err = s->err;
        return res;
    }
    proven_u8str_view_t view = { .ptr = chunk.ptr, .size = chunk.size };
    /* append_grow is failure-atomic: it takes all of it or none of it. */
    res.err = proven_u8str_append_grow(s->alloc, s->str, view);
    if (!proven_is_ok(res.err)) {
        s->err = res.err;
        return res;
    }
    res.value = chunk.size;
    return res;
}

/*
 * The allocation that fails mid-render leaves the string holding a PREFIX of the output -
 * valid and missing its end. There is nothing to push out (the string IS
 * the sink), so this writer had no flush at all and proven_writer_flush answered PROVEN_OK
 * for it. "Render, render, render, check the flush" is what every caller does, and it was
 * told a truncated document was whole.
 */
static proven_err_t writer_u8str_flush(void *ctx) {
    proven_writer_u8str_t *s = (proven_writer_u8str_t *)ctx;
    if (!s) return PROVEN_ERR_INVALID_ARG;
    return s->err;
}

proven_writer_t proven_writer_from_u8str(proven_writer_u8str_t *state, proven_u8str_t *str, proven_allocator_t alloc) {
    if (!state || !str) return (proven_writer_t){0};
    state->str = str;
    state->alloc = alloc;
    state->err = PROVEN_OK;
    return (proven_writer_t){ .ctx = state, .write_fn = writer_u8str_write, .flush_fn = writer_u8str_flush };
}
