/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_INTERNAL_STD_H
#define PROVEN_INTERNAL_STD_H
static inline proven_sys_io_handle_t sys_handle(proven_file_t f) {
#if defined(_WIN32) || defined(_WIN64)
    return (proven_sys_io_handle_t){ .handle = f.internal.ptr };
#else
    return (proven_sys_io_handle_t){ .fd = f.internal.fd };
#endif
}

/* The console edge: proven_internal_console.h does the text, the PAL does the units. */
static inline proven_result_size_t console_write_units(void *ctx, const proven_u16 *u, proven_size_t n) {
    proven_sys_result_size_t r = proven_sys_io_console_write_u16(sys_handle(*(const proven_file_t *)ctx), u, n);
    return (proven_result_size_t){ r.err, r.value };
}

static inline proven_result_size_t console_read_units(void *ctx, proven_u16 *u, proven_size_t cap) {
    proven_sys_result_size_t r = proven_sys_io_console_read_u16(sys_handle(*(const proven_file_t *)ctx), u, cap);
    return (proven_result_size_t){ r.err, r.value };
}

static inline proven_console_io_t console_io(proven_file_t *file) {
    return (proven_console_io_t){ file, console_write_units, console_read_units };
}


#endif
