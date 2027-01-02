/* SPDX-License-Identifier: MIT */
#include "proven/stream.h"
#include "../../platform/proven_sys_mem.h"

#include "proven/io_fmt.h"
// -------------------------------------------------------------
// Formatting straight into a writer
// -------------------------------------------------------------

proven_fmt_result_t proven_fmt_to_writer_v2_impl(proven_writer_t w, proven_mem_mut_t scratch,
                                              const char *fmt, const proven_arg_t *args, proven_size_t args_count) {
    proven_fmt_result_t res = {0};
    if (!proven_writer_is_valid(w) || !scratch.ptr || scratch.size == 0 || !fmt) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }

    /* Borrowed over the caller's memory: this allocates nothing, and the atomic
     * (non-truncating) mode means a line that does not fit is refused rather than
     * cut in half. A reader must never see half a line. */
    proven_u8str_t s = proven_u8str_borrow(scratch.ptr, scratch.size);
    res = proven_fmt_fixed_internal(&s, false, fmt, args, args_count);
    if (!proven_is_ok(res.err)) return res;

    proven_err_t werr = proven_writer_write_str(w, proven_u8str_as_view(&s));
    if (!proven_is_ok(werr)) res.err = werr;
    return res;
}
