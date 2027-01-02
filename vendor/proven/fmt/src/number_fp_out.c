/* SPDX-License-Identifier: MIT */
#include "number_internal.h"
#include "proven/float_format.h"
proven_err_t proven_numfmt_f64(const proven_numfmt_t *f, double v, int decimals, proven_mem_mut_t out, proven_size_t *written) {
    if (decimals < 0 || decimals > 340) return PROVEN_ERR_INVALID_ARG;
    char buf[720];                                       /* 309 integer digits, the mark, 340 decimals */
    proven_float_format_options_t opt = proven_float_format_options_fixed_default();
    opt.precision = decimals;
    opt.never_scientific = true;
    opt.printf_specials = true;
    proven_size_t n = 0;
    const proven_err_t e = proven_float_format_f64_policy(buf, sizeof buf, v, PROVEN_FLOAT_FORMAT_POLICY_DEFAULT, opt, &n);
    if (e != PROVEN_OK) return e;
    return proven_localize(f, buf, n, out, written);
}
