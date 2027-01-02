/* SPDX-License-Identifier: MIT */
#include "number_internal.h"
#include "proven/float_parse.h"
proven_err_t proven_numfmt_parse_f64(const proven_numfmt_t *f, proven_u8str_view_t s, proven_size_t *used, double *out) {
    if (!f || !out) return PROVEN_ERR_INVALID_ARG;
    char buf[1001];
    proven_size_t taken = 0;
    const proven_size_t n = proven_delocalize(f, s, true, buf, sizeof buf, &taken);
    if (!n) return PROVEN_ERR_INVALID_ARG;
    if (!used && taken != s.size) return PROVEN_ERR_INVALID_ARG;
    const proven_parse_double_result_t r = proven_parse_double_ascii((proven_u8str_view_t){ (const proven_byte_t *)buf, n });
    if (r.err != PROVEN_OK && r.err != PROVEN_ERR_OVERFLOW) return r.err;
    if (used) *used = taken;
    *out = r.val;
    return r.err;
}
