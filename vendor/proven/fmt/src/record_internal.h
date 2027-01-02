/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_RECORD_INTERNAL_H
#define PROVEN_RECORD_INTERNAL_H
#include "proven/record.h"

static bool overlaps(proven_mem_view_t a, proven_mem_view_t b) {
    if (!a.size || !b.size) return false;
    proven_uintptr_t x = (proven_uintptr_t)a.ptr, y = (proven_uintptr_t)b.ptr;
    return x <= y ? y-x < a.size : x-y < b.size;
}
static proven_mem_view_t object(proven_dest_t *d) {
    proven_size_t n = 0;
    switch (d->kind) {
    case PROVEN_DEST_U32: n=sizeof(proven_u32); break;
    case PROVEN_DEST_I32: n=sizeof(proven_i32); break;
    case PROVEN_DEST_CHAR: n=sizeof(char); break;
    case PROVEN_DEST_VIEW: n=sizeof(proven_u8str_view_t); break;
    case PROVEN_DEST_COPY: n=sizeof(proven_u8str_t); break;
    }
    return (proven_mem_view_t){d->ptr,n};
}
static proven_mem_view_t storage(proven_dest_t *d) {
    if (d->kind != PROVEN_DEST_COPY) return (proven_mem_view_t){0};
    proven_u8str_t *s = d->ptr;
    return (proven_mem_view_t){s->internal.ptr,s->internal.cap};
}

static inline proven_err_t validate_destinations(proven_mem_view_t src, proven_mem_view_t fmt,
                                                 proven_dest_t *dest, proven_size_t count) {
    if ((src.size && !src.ptr) || (fmt.size && !fmt.ptr) || (count && !dest))
        return PROVEN_ERR_INVALID_ARG;
    proven_size_t bytes;
    if (PROVEN_CKD_MUL(&bytes,count,sizeof *dest)) return PROVEN_ERR_OVERFLOW;
    proven_mem_view_t args = {(const proven_byte_t *)dest,bytes};
    if (overlaps(args,src) || overlaps(args,fmt)) return PROVEN_ERR_INVALID_ARG;
    for (proven_size_t i=0; i<count; ++i) {
        proven_dest_t *d=&dest[i];
        if (!d->ptr || !object(d).size) return PROVEN_ERR_INVALID_ARG;
        if (d->kind == PROVEN_DEST_COPY) {
            proven_u8str_t *s=d->ptr;
            if (s->internal.len > s->internal.cap || (s->internal.cap && !s->internal.ptr))
                return PROVEN_ERR_INVALID_ARG;
        }
        proven_mem_view_t obj=object(d), buf=storage(d);
        if (overlaps(obj,buf) || overlaps(obj,args) || overlaps(buf,args) ||
            overlaps(obj,src) || overlaps(buf,src) || overlaps(obj,fmt) || overlaps(buf,fmt))
            return PROVEN_ERR_INVALID_ARG;
        for (proven_size_t j=0; j<i; ++j) {
            proven_mem_view_t o=object(&dest[j]), b=storage(&dest[j]);
            if (overlaps(obj,o) || overlaps(obj,b) || overlaps(buf,o) || overlaps(buf,b))
                return PROVEN_ERR_INVALID_ARG;
        }
    }
    return PROVEN_OK;
}
#endif
