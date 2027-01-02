/* SPDX-License-Identifier: MIT */
#include "proven/integer.h"

static proven_err_t magnitude(proven_mem_view_t src, proven_u32 q, proven_u32 r, proven_u32 *out) {
    if (!src.size || !src.ptr || !out) return PROVEN_ERR_INVALID_ARG;
    proven_u32 n = 0;
    for (proven_size_t i = 0; i < src.size; ++i) {
        unsigned d = (unsigned)src.ptr[i] - '0';
        if (d > 9) return PROVEN_ERR_INVALID_ARG;
        if (n > q || (n == q && d > r)) return PROVEN_ERR_OVERFLOW;
        n = n * 10u + d;
    }
    *out = n;
    return PROVEN_OK;
}

proven_err_t proven_get_u32(proven_mem_view_t src, proven_u32 *out) {
    return magnitude(src, UINT32_MAX / 10u, UINT32_MAX % 10u, out);
}

proven_err_t proven_get_i32(proven_mem_view_t src, proven_i32 *out) {
    if (!out) return PROVEN_ERR_INVALID_ARG;
    bool neg = src.size && src.ptr && *src.ptr == '-';
    if (neg) { ++src.ptr; --src.size; }
    proven_u32 u;
    proven_err_t err = magnitude(src, INT32_MAX / 10u, INT32_MAX % 10u + neg, &u);
    if (err) return err;
    if (!neg) *out = (proven_i32)u;
    else if (u == (proven_u32)INT32_MAX + 1u) *out = INT32_MIN;
    else *out = -(proven_i32)u;
    return PROVEN_OK;
}
