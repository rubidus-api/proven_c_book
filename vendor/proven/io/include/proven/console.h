/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_CONSOLE_H
#define PROVEN_CONSOLE_H
#include "proven/sysio.h"
#include "proven/format.h"
#include "proven/record.h"

/* Caller-owned buffers must be disjoint. Keep them and all attached endpoints alive.
 * Standard handles are borrowed. Output is one bounded record per call, flushed
 * before returning. A failed transport is sticky. No implicit replay or close. */
typedef struct {
    proven_reader_buffered_t input;
    proven_mem_mut_t output;
    proven_writer_t sink;
    proven_sysio_std_t std_in, std_out;
    proven_err_t failure;
    proven_size_t accepted;
    bool attached, started;
} proven_console_t;

static inline proven_console_t proven_console(proven_byte_t *input, proven_size_t in_size,
                                              proven_byte_t *output, proven_size_t out_size) {
    proven_console_t io = {.input.buf={input,in_size}, .output={output,out_size}};
    if ((in_size && !input) || (out_size && !output) ||
        (in_size && out_size && (proven_range_contains_ptr(input,in_size,output,1,NULL) ||
                                proven_range_contains_ptr(output,out_size,input,1,NULL))))
        io.failure=PROVEN_ERR_INVALID_ARG;
    return io;
}

/* Use a file, memory or a device instead of standard handles. Unused directions
 * may be zero-initialized. This does not transfer ownership. */
static inline proven_console_t proven_console_attach(proven_reader_t r, proven_writer_t w,
                                                      proven_mem_mut_t input, proven_mem_mut_t output) {
    proven_console_t io = proven_console(input.ptr,input.size,output.ptr,output.size);
    io.input.inner=r;
    io.sink=w;
    io.attached=true;
    return io;
}

[[nodiscard]] proven_err_t proven_console_print(proven_console_t *io, proven_u8str_view_t pattern,
                                                const proven_field_t *fields, proven_size_t count);
/* Views expire on the next input attempt. Copy targets retain their own bytes.
 * Destinations and descriptor memory must not overlap either console buffer. */
[[nodiscard]] proven_err_t proven_console_scan(proven_console_t *io, proven_u8str_view_t pattern,
                                               proven_dest_t *dest, proven_size_t count);

/* Short literal calls support up to eight arguments. Use the functions above
 * for counted runtime patterns and arbitrary list lengths. Each expression
 * is evaluated once. A C character literal has type int: cast it to char. */
#define PROVEN_MAP_1(F,a) F(a)
#define PROVEN_MAP_2(F,a,...) F(a), PROVEN_MAP_1(F,__VA_ARGS__)
#define PROVEN_MAP_3(F,a,...) F(a), PROVEN_MAP_2(F,__VA_ARGS__)
#define PROVEN_MAP_4(F,a,...) F(a), PROVEN_MAP_3(F,__VA_ARGS__)
#define PROVEN_MAP_5(F,a,...) F(a), PROVEN_MAP_4(F,__VA_ARGS__)
#define PROVEN_MAP_6(F,a,...) F(a), PROVEN_MAP_5(F,__VA_ARGS__)
#define PROVEN_MAP_7(F,a,...) F(a), PROVEN_MAP_6(F,__VA_ARGS__)
#define PROVEN_MAP_8(F,a,...) F(a), PROVEN_MAP_7(F,__VA_ARGS__)
#define PROVEN_MAP_PICK(_1,_2,_3,_4,_5,_6,_7,_8,N,...) N
#define PROVEN_MAP_FIELDS(F,...) PROVEN_MAP_PICK(__VA_ARGS__, PROVEN_MAP_8, PROVEN_MAP_7, \
    PROVEN_MAP_6, PROVEN_MAP_5, PROVEN_MAP_4, PROVEN_MAP_3, PROVEN_MAP_2, PROVEN_MAP_1)(F,__VA_ARGS__)
#define PROVEN_PRINT_LIST(...) ((const proven_field_t[]){PROVEN_MAP_FIELDS(PROVEN_FIELD,__VA_ARGS__)})
#define PROVEN_PRINT_EMPTY(io,s) proven_console_print((io),PROVEN_LIT(s),NULL,0)
#define PROVEN_PRINT_VALUES(io,s,...) proven_console_print((io),PROVEN_LIT(s),PROVEN_PRINT_LIST(__VA_ARGS__), \
    sizeof PROVEN_PRINT_LIST(__VA_ARGS__)/sizeof(proven_field_t))
#define PROVEN_PRINT_PICK(first,...) first
#define proven_printf(io,s,...) PROVEN_PRINT_PICK(__VA_OPT__(PROVEN_PRINT_VALUES,) PROVEN_PRINT_EMPTY) \
    ((io),s __VA_OPT__(,) __VA_ARGS__)
#define PROVEN_SCAN_LIST(...) ((proven_dest_t[]){PROVEN_MAP_FIELDS(PROVEN_DEST,__VA_ARGS__)})
#define proven_scanln(io,s,...) proven_console_scan((io),PROVEN_LIT(s),PROVEN_SCAN_LIST(__VA_ARGS__), \
    sizeof PROVEN_SCAN_LIST(__VA_ARGS__)/sizeof(proven_dest_t))
#endif
