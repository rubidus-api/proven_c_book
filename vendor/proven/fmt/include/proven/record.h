/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_RECORD_H
#define PROVEN_RECORD_H
#include "proven/integer.h"
#include "proven/u8str.h"

/* A complete, immutable record. A view borrows the input. A string must be
 * initialized and is overwritten in place, without growth or a terminator.
 * The descriptors are scratch space. Keep them separate from all destinations. */
typedef enum {
    PROVEN_DEST_U32, PROVEN_DEST_I32, PROVEN_DEST_CHAR, PROVEN_DEST_VIEW, PROVEN_DEST_COPY
} proven_dest_kind_t;
typedef struct {
    proven_dest_kind_t kind;
    void *ptr;
    union { proven_u32 u; proven_i32 i; char c; proven_u8str_view_t text; } pending;
} proven_dest_t;
#define PROVEN_DEST(p) ((proven_dest_t){.kind=_Generic((p), \
    proven_u32 *: PROVEN_DEST_U32, proven_i32 *: PROVEN_DEST_I32, char *: PROVEN_DEST_CHAR, \
    proven_u8str_view_t *: PROVEN_DEST_VIEW, proven_u8str_t *: PROVEN_DEST_COPY), .ptr=(p)})

/* Anonymous {} fields match one nonempty token. ASCII whitespace separates
 * tokens. A non-space literal following a field delimits it. Adjacent fields
 * are ambiguous. A mismatch leaves all destinations unchanged. */
[[nodiscard]] proven_err_t proven_parse_args(proven_u8str_view_t record, proven_u8str_view_t pattern,
                                             proven_dest_t *dest, proven_size_t count);
#endif
