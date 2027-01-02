/* SPDX-License-Identifier: MIT */
#include "proven/stream.h"
#include "../../platform/proven_sys_mem.h"

/* --- a file ----------------------------------------------------------- */

static proven_result_size_t writer_file_write(void *ctx, proven_mem_view_t chunk) {
    proven_result_size_t res = {0};
    proven_file_t *file = (proven_file_t *)ctx;
    if (!file) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    /* proven_fs_write is a single write: it reports exactly how many bytes the OS
     * took. That count is the whole point - proven_fs_write_all would swallow it and
     * report only the error, which is how the buffered writer used to duplicate the
     * prefix that had already gone out. */
    return proven_fs_write(*file, chunk);
}

proven_writer_t proven_writer_from_file(proven_file_t *file) {
    if (!file) return (proven_writer_t){0};
    return (proven_writer_t){ .ctx = file, .write_fn = writer_file_write, .flush_fn = (void *)0 };
}

/* --- a file ------------------------------------------------------------ */

static proven_result_size_t reader_file_read(void *ctx, proven_mem_mut_t dest) {
    proven_result_size_t res = {0};
    proven_file_t *file = (proven_file_t *)ctx;
    if (!file) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    return proven_fs_read(*file, dest);
}

proven_reader_t proven_reader_from_file(proven_file_t *file) {
    if (!file) return (proven_reader_t){0};
    return (proven_reader_t){ .ctx = file, .read_fn = reader_file_read };
}
