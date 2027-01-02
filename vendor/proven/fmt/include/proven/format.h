/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_FORMAT_H
#define PROVEN_FORMAT_H
#include "proven/integer.h"
#include "proven/u8str.h"

/* All storage is borrowed for the call. Input and output must be disjoint.
 * A renderer produces one complete field, before padding. A short field returns
 * OUT_OF_BOUNDS, written=0 and the required size. Prefix counts sign/base bytes. */
typedef struct {
    proven_size_t width, precision;
    bool has_precision, alternate, zero;
    char sign, kind, align, fill;
} proven_field_spec_t;
typedef struct {
    proven_err_t err;
    proven_size_t written, required, prefix;
} proven_field_size_t;
typedef proven_field_size_t (*proven_field_fn)(proven_mem_mut_t, const proven_field_spec_t *, const void *);
typedef struct {
    proven_mem_mut_t dst;
    proven_u8str_view_t pattern;
    proven_size_t used;
    proven_err_t err;
} proven_fmt_cursor_t;

/* Anonymous fields only. Errors stick. Publish the view only after finish. */
proven_fmt_cursor_t proven_fmt_begin(proven_mem_mut_t dst, proven_u8str_view_t pattern);
void proven_fmt_u32(proven_fmt_cursor_t *f, proven_u32 value);
void proven_fmt_i32(proven_fmt_cursor_t *f, proven_i32 value);
void proven_fmt_char(proven_fmt_cursor_t *f, char value);
void proven_fmt_text(proven_fmt_cursor_t *f, proven_u8str_view_t value);
void proven_fmt_field(proven_fmt_cursor_t *f, proven_field_fn render, const void *object);
[[nodiscard]] proven_result_mem_view_t proven_fmt_finish(proven_fmt_cursor_t *f);

typedef enum {
    PROVEN_FIELD_U32, PROVEN_FIELD_I32, PROVEN_FIELD_CHAR, PROVEN_FIELD_TEXT, PROVEN_FIELD_EXTERNAL
} proven_field_kind_t;
typedef struct {
    proven_field_kind_t kind;
    union {
        proven_u32 u;
        proven_i32 i;
        char c;
        proven_u8str_view_t text;
        struct { proven_field_fn render; const void *object; } external;
    } as;
} proven_field_t;
static inline proven_field_t proven_field_u32(proven_u32 v) {
    return (proven_field_t){.kind=PROVEN_FIELD_U32, .as.u=v};
}
static inline proven_field_t proven_field_i32(proven_i32 v) {
    return (proven_field_t){.kind=PROVEN_FIELD_I32, .as.i=v};
}
static inline proven_field_t proven_field_char(char v) {
    return (proven_field_t){.kind=PROVEN_FIELD_CHAR, .as.c=v};
}
static inline proven_field_t proven_field_text(proven_u8str_view_t v) {
    return (proven_field_t){.kind=PROVEN_FIELD_TEXT, .as.text=v};
}
static inline proven_field_t proven_field_external(proven_field_fn render, const void *obj) {
    return (proven_field_t){.kind=PROVEN_FIELD_EXTERNAL, .as.external={render,obj}};
}
static inline proven_field_t proven_field_identity(proven_field_t v) { return v; }
#define PROVEN_FIELD(x) _Generic((x), proven_u32: proven_field_u32, proven_i32: proven_field_i32, \
    char: proven_field_char, proven_u8str_view_t: proven_field_text, proven_field_t: proven_field_identity)(x)

/* Zero-based explicit indices may repeat. Automatic fields use all arguments in order.
 * The count is the actual array length. A null pointer is valid for an empty list. */
[[nodiscard]] proven_result_mem_view_t proven_format_args(proven_mem_mut_t dst,
    proven_u8str_view_t pattern, const proven_field_t *args, proven_size_t count);
#endif
