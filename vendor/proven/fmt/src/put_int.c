/* SPDX-License-Identifier: MIT */
#include "proven/integer.h"

static proven_err_t emit(proven_mem_mut_t dst, proven_u32 magnitude,
                         bool negative, proven_size_t *written) {
    if (!written) return PROVEN_ERR_INVALID_ARG;
    *written = 0;
    if (dst.size && !dst.ptr) return PROVEN_ERR_INVALID_ARG;
    proven_byte_t digits[11];
#ifdef PROVEN_INTEGER_NO_DIV
    static const proven_u32 powers[10] = {1000000000u, 100000000u, 10000000u,
        1000000u, 100000u, 10000u, 1000u, 100u, 10u, 1u};
    proven_size_t n = 0;
    if (negative) digits[n++] = '-';
    bool started = false;
    for (unsigned j = 0; j < 10; ++j) {
        unsigned d = 0;
        while (magnitude >= powers[j]) {
            magnitude -= powers[j];
            ++d;
        }
        if (d || started || j == 9) {
            digits[n++] = (proven_byte_t)('0' + d);
            started = true;
        }
    }
    proven_size_t i = 0;
#else
    proven_size_t i = sizeof digits;
    do {
        digits[--i] = (proven_byte_t)('0' + magnitude % 10u);
        magnitude /= 10u;
    } while (magnitude);
    if (negative) digits[--i] = '-';
    proven_size_t n = sizeof digits - i;
#endif
    if (n > dst.size) return PROVEN_ERR_OUT_OF_BOUNDS;
    for (proven_size_t j = 0; j < n; ++j) dst.ptr[j] = digits[i + j];
    *written = n;
    return PROVEN_OK;
}

proven_err_t proven_put_u32(proven_mem_mut_t dst, proven_u32 v, proven_size_t *written) {
    return emit(dst, v, false, written);
}

proven_err_t proven_put_i32(proven_mem_mut_t dst, proven_i32 v, proven_size_t *written) {
    proven_u32 u = (proven_u32)v;
    return emit(dst, v < 0 ? 0u - u : u, v < 0, written);
}
