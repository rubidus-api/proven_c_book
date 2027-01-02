/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_FORMAT_INTERNAL_H
#define PROVEN_FORMAT_INTERNAL_H
#include "proven/format.h"
typedef struct {
    proven_field_spec_t spec;
    bool indexed;
    proven_size_t index;
} proven_placeholder_t;
bool proven_next_field_(proven_fmt_cursor_t *f, proven_placeholder_t *p, bool list);
void proven_emit_field_(proven_fmt_cursor_t *f, proven_field_spec_t spec, proven_field_t v);
#endif
