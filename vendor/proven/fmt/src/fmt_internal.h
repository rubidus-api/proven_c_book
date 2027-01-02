/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_FMT_INTERNAL_H
#define PROVEN_FMT_INTERNAL_H

#include "proven/fmt.h"

typedef struct proven_fmt_spec {
    char fill;
    char align;      // '<', '>', '^'
    int  width;
    int  precision;  // -1 when unset
    char type;       // 0, 'x', 'X', 'o', 'b', 'd', 'f', 'e', 'E', 'g', 'G', 'r'
    char sign;       // 0, '+', ' '
    bool alt;        // '#' - 0x / 0o / 0b prefix; on f, e, E, g, G printf's alternative form
    bool hex;        // kept: true when type is 'x' or 'X'
} proven_fmt_spec_t;

typedef struct proven_fmt_ctx {
    proven_u8str_t *str;
    proven_err_t    err;
    proven_size_t   written;
    proven_size_t   required;
    bool            measure_only;
    bool            count_only;     /* proven_fmt_arg_count: the format is read, nothing is rendered */
} proven_fmt_ctx_t;

void proven_fmt_append_view(proven_fmt_ctx_t *ctx, proven_u8str_view_t view);
void proven_fmt_append_byte(proven_fmt_ctx_t *ctx, proven_u8 b);
void proven_append_padding(proven_fmt_ctx_t *ctx, char fill, int count);
void proven_render_with_spec(proven_fmt_ctx_t *ctx, const char *val, proven_size_t val_len, proven_fmt_spec_t spec);

proven_fmt_result_t proven_fmt_validate_(proven_u8str_t *str, const char *fmt, const proven_arg_t *args, proven_size_t args_count);
proven_err_t proven_fmt_arg_mismatch_(const char *fmt, proven_size_t args_count);
void proven_fmt_run_(proven_fmt_ctx_t *ctx, const char *fmt, const proven_arg_t *args, proven_size_t args_count, proven_size_t *max_idx);

#endif /* PROVEN_FMT_INTERNAL_H */
