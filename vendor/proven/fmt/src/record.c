/* SPDX-License-Identifier: MIT */
#include "record_internal.h"

static bool space(unsigned c) { return c == ' ' || (c >= 9 && c <= 13); }
static proven_err_t prepare(proven_dest_t *d, proven_u8str_view_t t) {
    if (!t.size) return PROVEN_ERR_INVALID_ARG;
    switch (d->kind) {
    case PROVEN_DEST_U32: return proven_get_u32(proven_mem_view_from_u8(t),&d->pending.u);
    case PROVEN_DEST_I32: return proven_get_i32(proven_mem_view_from_u8(t),&d->pending.i);
    case PROVEN_DEST_CHAR:
        if (t.size != 1) return PROVEN_ERR_INVALID_ARG;
        d->pending.c = (char)t.ptr[0];
        break;
    case PROVEN_DEST_COPY:
        if (t.size > storage(d).size) return PROVEN_ERR_OUT_OF_BOUNDS;
        d->pending.text = t;
        break;
    case PROVEN_DEST_VIEW: d->pending.text = t; break;
    }
    return PROVEN_OK;
}

static void commit(proven_dest_t *d) {
    switch (d->kind) {
    case PROVEN_DEST_U32: *(proven_u32 *)d->ptr = d->pending.u; break;
    case PROVEN_DEST_I32: *(proven_i32 *)d->ptr = d->pending.i; break;
    case PROVEN_DEST_CHAR: *(char *)d->ptr = d->pending.c; break;
    case PROVEN_DEST_VIEW: *(proven_u8str_view_t *)d->ptr = d->pending.text; break;
    case PROVEN_DEST_COPY: {
        proven_u8str_t *s = d->ptr;
        for (proven_size_t j=0; j<d->pending.text.size; ++j) s->internal.ptr[j]=d->pending.text.ptr[j];
        s->internal.len = d->pending.text.size;
        break;
    }
    }
}

proven_err_t proven_parse_args(proven_u8str_view_t record, proven_u8str_view_t pattern,
                               proven_dest_t *dest, proven_size_t count) {
    proven_err_t check = validate_destinations(proven_mem_view_from_u8(record),
                                               proven_mem_view_from_u8(pattern), dest, count);
    if (check) return check;
    proven_size_t pos=0, arg=0;
    for (proven_size_t i=0; i<pattern.size; ++i) {
        unsigned c = pattern.ptr[i];
        if (space(c)) {
            while (pos<record.size && space(record.ptr[pos])) ++pos;
            continue;
        }
        if (c == '{' || c == '}') {
            if (++i == pattern.size) return PROVEN_ERR_INVALID_FORMAT;
            if (c == '{' && pattern.ptr[i] == '}') {
                if (arg == count) return PROVEN_ERR_INVALID_ARG;
                if (i+1 < pattern.size && pattern.ptr[i+1]=='{' &&
                    (pattern.size-i<3 || pattern.ptr[i+2]!='{')) return PROVEN_ERR_INVALID_FORMAT;
                unsigned stop = i+1 < pattern.size ? pattern.ptr[i+1] : 256;
                while (pos<record.size && space(record.ptr[pos])) ++pos;
                proven_size_t start=pos;
                while (pos<record.size && !space(record.ptr[pos]) && record.ptr[pos]!=stop) ++pos;
                if (pos==start) return PROVEN_ERR_INVALID_ARG;
                proven_err_t err=prepare(&dest[arg++],(proven_u8str_view_t){record.ptr+start,pos-start});
                if (err) return err;
                continue;
            }
            if (pattern.ptr[i] != c) return PROVEN_ERR_INVALID_FORMAT;
        }
        if (pos==record.size || record.ptr[pos++] != c) return PROVEN_ERR_INVALID_ARG;
    }
    while (pos<record.size && space(record.ptr[pos])) ++pos;
    if (pos != record.size || arg != count) return PROVEN_ERR_INVALID_ARG;
    for (proven_size_t i=0; i<count; ++i) commit(&dest[i]);
    return PROVEN_OK;
}
