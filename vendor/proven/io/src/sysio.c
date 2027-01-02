/* SPDX-License-Identifier: MIT */
#include "proven/sysio.h"
#include "proven/heap.h"
#include "proven/utf.h"
#include "proven_internal_console.h"
#include "../../platform/proven_sys_io.h"
#include "../../platform/proven_sys_mem.h"

proven_file_t proven_sysio_stdin(void) {
    proven_sys_io_handle_t sh = proven_sys_io_std_in();
    proven_file_t f = {0};
#if defined(_WIN32) || defined(_WIN64)
    f.internal.ptr = sh.handle;
#else
    f.internal.fd = sh.fd;
#endif
    return f;
}

proven_file_t proven_sysio_stdout(void) {
    proven_sys_io_handle_t sh = proven_sys_io_std_out();
    proven_file_t f = {0};
#if defined(_WIN32) || defined(_WIN64)
    f.internal.ptr = sh.handle;
#else
    f.internal.fd = sh.fd;
#endif
    return f;
}

proven_file_t proven_sysio_stderr(void) {
    proven_sys_io_handle_t sh = proven_sys_io_std_err();
    proven_file_t f = {0};
#if defined(_WIN32) || defined(_WIN64)
    f.internal.ptr = sh.handle;
#else
    f.internal.fd = sh.fd;
#endif
    return f;
}

// -----------------------------------------------------------------------------
// The standard streams, as writers and readers
// -----------------------------------------------------------------------------

/*
 * The whole bridge is this: a standard handle parked in caller-owned storage, so that
 * stream.h's writer and reader - which take a proven_file_t * and require it to outlive them -
 * have something stable to point at. Everything else is composition; nothing here re-implements
 * what stream.c already does, which is the point. A second buffered reader would be a second
 * place for the same bug.
 */

#include "proven_internal_std.h"
static proven_result_size_t std_console_write(void *ctx, proven_mem_view_t chunk) {
    proven_sysio_std_t *st = ctx;
    return proven_console_write_utf8(console_io(&st->file), &st->carry, chunk.ptr, chunk.size);
}

static proven_err_t std_console_flush(void *ctx) {
    proven_sysio_std_t *st = ctx;
    return proven_console_flush(&st->carry);
}

static proven_result_size_t std_console_read(void *ctx, proven_mem_mut_t dest) {
    proven_sysio_std_t *st = ctx;
    return proven_console_read_utf8(console_io(&st->file), &st->carry, dest.ptr, dest.size);
}

/* Park `file` in `st` and decide, once, whether it is a console. */
static void std_bind(proven_sysio_std_t *st, proven_file_t file) {
    st->file = file;
    st->console = proven_sys_io_is_console(sys_handle(file));
    st->carry = (proven_sysio_carry_t){0};
}

static proven_writer_t std_writer(proven_sysio_std_t *st) {
    if (st->console) return (proven_writer_t){ st, std_console_write, std_console_flush };
    return proven_writer_from_file(&st->file);
}

static proven_reader_t std_reader(proven_sysio_std_t *st) {
    if (st->console) return (proven_reader_t){ st, std_console_read };
    return proven_reader_from_file(&st->file);
}

proven_writer_t proven_sysio_stdout_writer(proven_sysio_std_t *st) {
    if (!st) return (proven_writer_t){0};
    std_bind(st, proven_sysio_stdout());
    return std_writer(st);
}

proven_writer_t proven_sysio_stderr_writer(proven_sysio_std_t *st) {
    if (!st) return (proven_writer_t){0};
    std_bind(st, proven_sysio_stderr());
    return std_writer(st);
}

proven_reader_t proven_sysio_stdin_reader(proven_sysio_std_t *st) {
    if (!st) return (proven_reader_t){0};
    std_bind(st, proven_sysio_stdin());
    return std_reader(st);
}

// -----------------------------------------------------------------------------
// Buffered output
// -----------------------------------------------------------------------------

proven_writer_t proven_sysio_file_buffered(proven_sysio_out_t *st, proven_file_t file, proven_mem_mut_t buf) {
    if (!st || !buf.ptr || buf.size == 0) return (proven_writer_t){0};

    std_bind(&st->std, file);
    return proven_writer_buffered(&st->buffered, std_writer(&st->std), buf);
}

proven_writer_t proven_sysio_stdout_buffered(proven_sysio_out_t *st, proven_mem_mut_t buf) {
    return proven_sysio_file_buffered(st, proven_sysio_stdout(), buf);
}

// -----------------------------------------------------------------------------
// Line input
// -----------------------------------------------------------------------------

proven_err_t proven_sysio_lines_open(proven_sysio_lines_t *st, proven_file_t file, proven_mem_mut_t buf) {
    if (!st || !buf.ptr || buf.size == 0) return PROVEN_ERR_INVALID_ARG;

    std_bind(&st->std, file);
    proven_reader_t inner = std_reader(&st->std);

    /* Do not assume this succeeds just because the guards above passed. If the two ever drift
     * apart, discarding the result leaves st->buffered uninitialised and the first read_line
     * hands the caller its own stack. */
    proven_reader_t r = proven_reader_buffered(&st->buffered, inner, buf);
    if (!proven_reader_is_valid(r)) return PROVEN_ERR_INVALID_ARG;

    return PROVEN_OK;
}

proven_err_t proven_sysio_stdin_lines(proven_sysio_lines_t *st, proven_mem_mut_t buf) {
    return proven_sysio_lines_open(st, proven_sysio_stdin(), buf);
}

proven_result_u8str_view_t proven_sysio_read_line(proven_sysio_lines_t *st) {
    if (!st) return (proven_result_u8str_view_t){ .err = PROVEN_ERR_INVALID_ARG };

    /*
     * Re-bind the inner reader to THIS struct's handle before reading.
     *
     * proven_sysio_lines_t contains a pointer to itself: the buffered reader's inner reader
     * addresses `&st->std.file`. A caller who moves or copies the struct - and this function
     * takes it by pointer, which is exactly the shape that says "relocatable" - would leave the
     * inner reader pointing into the original storage, which may be gone. One assignment makes
     * the implied contract true instead of a footgun.
     */
    st->buffered.inner = std_reader(&st->std);

    return proven_reader_read_line(&st->buffered);
}

#ifndef PROVEN_NO_U16STR
proven_err_t proven_sysio_u16_lines_open(proven_sysio_u16_lines_t *st, proven_file_t file,
                                         proven_text_encoding_t enc, proven_u16 *buf, proven_size_t cap) {
    if (!st) return PROVEN_ERR_INVALID_ARG;
    std_bind(&st->std, file);
    return proven_u16_reader_init(&st->reader, std_reader(&st->std), enc, buf, cap);
}

proven_err_t proven_sysio_stdin_u16_lines(proven_sysio_u16_lines_t *st, proven_u16 *buf, proven_size_t cap) {
    return proven_sysio_u16_lines_open(st, proven_sysio_stdin(), PROVEN_TEXT_UTF8, buf, cap);
}

proven_result_u16str_view_t proven_sysio_read_u16_line(proven_sysio_u16_lines_t *st) {
    if (!st) return (proven_result_u16str_view_t){ .err = PROVEN_ERR_INVALID_ARG };
    /* Same self-pointer as proven_sysio_read_line, same one-line cure. */
    st->reader.inner = std_reader(&st->std);
    return proven_u16_reader_read_line(&st->reader);
}
#endif /* PROVEN_NO_U16STR */
