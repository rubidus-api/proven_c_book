/* SPDX-License-Identifier: MIT */
#include "proven/console.h"
#include "../../fmt/src/record_internal.h"

proven_err_t proven_console_scan(proven_console_t *io, proven_u8str_view_t pattern,
                                 proven_dest_t *dest, proven_size_t count) {
    if (!io) return PROVEN_ERR_INVALID_ARG;
    if (io->failure) return io->failure;
    proven_mem_view_t input = {io->input.buf.ptr,io->input.buf.size};
    proven_mem_view_t output = {io->output.ptr,io->output.size};
    if ((pattern.size && !pattern.ptr) || overlaps(input,proven_mem_view_from_u8(pattern)))
        return PROVEN_ERR_INVALID_ARG;
    proven_err_t err=validate_destinations(input,output,dest,count);
    if (err) return err;
    if (!io->attached && !io->started)
        io->input.inner=proven_sysio_stdin_reader(&io->std_in);
    io->started=true;
    if (!io->input.buf.size || !proven_reader_is_valid(io->input.inner)) return PROVEN_ERR_INVALID_ARG;
    proven_result_u8str_view_t line=proven_reader_read_line(&io->input);
    if (line.err) return line.err;
    return proven_parse_args(line.val,pattern,dest,count);
}
