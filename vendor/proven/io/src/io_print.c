/* SPDX-License-Identifier: MIT */
#include "proven/sysio.h"
#include "proven/heap.h"
#include "proven/utf.h"
#include "proven_internal_console.h"
#include "../../platform/proven_sys_io.h"
#include "../../platform/proven_sys_mem.h"

#include "proven/io_fmt.h"
#include "proven_internal_std.h"
proven_err_t proven_sysio_print_v2_impl(proven_file_t file, const char *fmt, const proven_arg_t *args, size_t args_count) {
    /*
     * A stack buffer first, the heap only if the line will not fit.
     *
     * This used to allocate a proven_u8str_t from the global heap for EVERY call:
     * ten thousand log lines meant ten thousand mallocs and ten thousand frees, on
     * the logging path - which is the one place an allocation is least welcome,
     * because a program logging its way out of an out-of-memory condition will fail
     * to log it.
     *
     * A typical line fits in 512 bytes and now costs zero allocations. A line that
     * does not still works: it falls back to the heap rather than being refused,
     * because refusing to print something because it is long would be worse.
     *
     * This is still one write syscall per call. That is deliberate and documented -
     * buffering would need hidden global state, which this library does not have.
     * A caller who wants ten thousand lines in a handful of syscalls builds a
     * proven_writer_buffered over their own memory; see stream.h.
     */
    proven_byte_t stack[512];
    proven_u8str_t str = proven_u8str_borrow(stack, sizeof stack);

    proven_fmt_result_t fmt_res = proven_fmt_fixed_internal(&str, false, fmt, args, args_count);

    proven_allocator_t heap = {0};
    bool used_heap = false;
    if (fmt_res.err == PROVEN_ERR_OUT_OF_BOUNDS) {
        heap = proven_heap_allocator();
        str = (proven_u8str_t){0};
        fmt_res = proven_u8str_fmt_v2_internal(heap, &str, false, fmt, (proven_allocator_t){0}, args, args_count);
        used_heap = true;
    }
    if (!proven_is_ok(fmt_res.err)) {
        if (used_heap && str.internal.ptr) heap.free_fn(heap.ctx, str.internal.ptr);
        return fmt_res.err;
    }

    proven_sys_io_handle_t handle = sys_handle(file);
    proven_err_t err;
    if (proven_sys_io_is_console(handle)) {
        /* A whole formatted text, so nothing is carried between calls: a character left open
         * at the end is a character the text never finished. */
        proven_sysio_carry_t carry = {0};
        proven_result_size_t c_res = proven_console_write_utf8(console_io(&file), &carry, str.internal.ptr, str.internal.len);
        err = proven_is_ok(c_res.err) ? proven_console_finish(&carry) : c_res.err;
    } else {
        proven_sys_result_size_t w_res = proven_sys_io_write_all(handle, str.internal.ptr, str.internal.len);
        err = proven_is_ok(w_res.err) ? PROVEN_OK : w_res.err;
    }

    if (used_heap && str.internal.ptr) heap.free_fn(heap.ctx, str.internal.ptr);
    return err;
}
