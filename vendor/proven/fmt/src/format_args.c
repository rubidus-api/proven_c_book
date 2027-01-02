/* SPDX-License-Identifier: MIT */
#include "format_internal.h"

proven_result_mem_view_t proven_format_args(proven_mem_mut_t dst, proven_u8str_view_t pattern,
                                           const proven_field_t *args, proven_size_t count) {
    proven_fmt_cursor_t f = proven_fmt_begin(dst,pattern);
    if (count && !args) f.err=PROVEN_ERR_INVALID_ARG;
    if (count > PROVEN_SIZE_MAX / sizeof *args) f.err=PROVEN_ERR_OVERFLOW;
    proven_placeholder_t p;
    bool first = true, indexed = false;
    proven_size_t n = 0;
    while (proven_next_field_(&f,&p,true)) {
        if (first) { indexed=p.indexed; first=false; }
        if (indexed != p.indexed) { f.err=PROVEN_ERR_INVALID_FORMAT; break; }
        proven_size_t i = indexed ? p.index : n++;
        if (i >= count) { f.err=PROVEN_ERR_INVALID_ARG; break; }
        proven_emit_field_(&f,p.spec,args[i]);
    }
    if (!f.err && !indexed && n != count) f.err=PROVEN_ERR_INVALID_ARG;
    return proven_fmt_finish(&f);
}
