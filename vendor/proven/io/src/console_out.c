/* SPDX-License-Identifier: MIT */
#include "proven/console.h"
#include "proven_internal_console.h"

proven_err_t proven_console_print(proven_console_t *io, proven_u8str_view_t pattern,
                                  const proven_field_t *fields, proven_size_t count) {
    if (!io) return PROVEN_ERR_INVALID_ARG;
    if (io->failure) return io->failure;
    io->accepted=0;
    proven_result_mem_view_t r=proven_format_args(io->output,pattern,fields,count);
    if (r.err) return r.err;
    proven_writer_t w=io->attached ? io->sink : proven_sysio_stdout_writer(&io->std_out);
    if (!proven_writer_is_valid(w)) return PROVEN_ERR_INVALID_ARG;
    while (io->accepted < r.value.size) {
        proven_mem_view_t rest={r.value.ptr+io->accepted,r.value.size-io->accepted};
        proven_result_size_t sent=proven_writer_write_partial(w,rest);
        io->accepted+=sent.value;
        if (sent.err) { io->failure=sent.err; return sent.err; }
    }
    io->failure=proven_writer_flush(w);
    if (!io->failure && !io->attached && io->std_out.console)
        io->failure=proven_console_finish(&io->std_out.carry);
    return io->failure;
}
