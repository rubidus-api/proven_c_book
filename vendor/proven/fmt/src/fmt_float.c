/* SPDX-License-Identifier: MIT */
#include "fmt_internal.h"
#ifndef PROVEN_FMT_NO_FLOAT
#include "proven/float_format.h"

void proven_render_decimal(proven_fmt_ctx_t *ctx, double value, const proven_fmt_spec_t *options) {
    proven_fmt_spec_t spec = *options;
    /*
     * The exact engine has always been able to do precision, fixed form and
     * shortest round-trip. The `{}` grammar simply could not reach it: every
     * float came out with exactly six decimals, forever, which is why a float
     * column could not be aligned - 12.5 rendered nine characters wide and
     * 100.0 rendered ten.
     */
    proven_float_format_options_t opt = proven_float_format_options_fixed_default();
    proven_float_format_policy_t policy = PROVEN_FLOAT_FORMAT_POLICY_DEFAULT;

    if (spec.type == 'r') {
        /* The shortest form that reads back - `{:g}` until v0.114.0. */
        opt = proven_float_format_options_shortest();
        policy = PROVEN_FLOAT_FORMAT_POLICY_RYU;
    } else if (spec.type == 'g' || spec.type == 'G') {
        /* printf %g: significant digits (six by default), the fixed or the
         * scientific form by the rounded value's exponent, trailing zeros dropped. */
        opt = proven_float_format_options_general();
        opt.precision = (spec.precision >= 0) ? spec.precision : 6;
        policy = PROVEN_FLOAT_FORMAT_POLICY_SIMPLE;
    } else if (spec.type == 'e' || spec.type == 'E') {
        /* Always scientific, printf %e: precision digits after the point (default 6). */
        opt.mode = PROVEN_FLOAT_FORMAT_MODE_SCIENTIFIC;
        opt.precision = (spec.precision >= 0) ? spec.precision : 6;
        policy = PROVEN_FLOAT_FORMAT_POLICY_SIMPLE;
    } else if (spec.precision >= 0 || spec.type == 'f') {
        opt.mode = PROVEN_FLOAT_FORMAT_MODE_FIXED;
        opt.precision = (spec.precision >= 0) ? spec.precision : 6;
        if (spec.type == 'f') {
            /* `%f` means no exponent, ever. Without this, `{:f}` on 1e20 gave
             * "1.000000e+20" - the scientific form it was asked to avoid -
             * and `{}` and `{:f}` were byte-identical for every input. */
            policy = PROVEN_FLOAT_FORMAT_POLICY_SIMPLE;
            opt.never_scientific = true;
        }
    }

    /*
     * Scratch big enough for the widest thing the grammar can ask for: the fixed
     * form of 1e308 is 309 integer digits, the spec allows up to 60 decimals, plus
     * a sign and a point. (The engine itself goes to 1100 decimals; the
     * grammar does not, and says so with PROVEN_ERR_OUT_OF_BOUNDS.)
     *
     * `{:f}` used to render into the shared 128-byte buffer and report anything
     * longer as PROVEN_ERR_INVALID_FORMAT - a *bad format string*. So `{:f}` on
     * 1e121 looked exactly like a typo in the spec, and no output buffer the caller
     * supplied could make it work. The number was fine; the scratch was not.
     */
    if (spec.type != 0 && spec.type != 'r') {
        /* A printf letter: printf's inf and nan, its `#`, and E/G in upper case. */
        opt.printf_specials = true;
        opt.alternate = spec.alt;
        opt.uppercase = (spec.type == 'E' || spec.type == 'G');
    }
    char fbuf[1536];
    proven_size_t flen = 0;
    proven_err_t ferr = proven_float_format_f64_policy(fbuf, sizeof fbuf, value,
                                                       policy, opt, &flen);
    if (ferr != PROVEN_OK) {
        /* Out of room is not a malformed spec. Say which it was. */
        ctx->err = (ferr == PROVEN_ERR_OUT_OF_BOUNDS) ? PROVEN_ERR_OUT_OF_BOUNDS
                                                      : PROVEN_ERR_INVALID_FORMAT;
        return;
    }

    /* A sign was asked for and the value is not negative: add it. */
    if (spec.sign && fbuf[0] != '-') {
        if (flen >= sizeof fbuf) {
            ctx->err = PROVEN_ERR_OUT_OF_BOUNDS;
            return;
        }
        for (proven_size_t i = flen; i > 0; --i) fbuf[i] = fbuf[i - 1];
        fbuf[0] = spec.sign;
        flen += 1;
    }

    /*
     * Zero-fill goes BETWEEN the sign and the digits, exactly as it does for an
     * integer: `{:08.2f}` on -3.14 is "-0003.14", never "000-3.14", which is not a
     * number a reader or a numeric column can make sense of. render_with_spec pads
     * the whole string, so the sign has to be lifted out and the zeros placed after
     * it here - the same fix render_integer already carries.
     */
    {
        /* printf pads infinity and NaN with spaces even under a 0 flag: "0000inf" is not
         * a number either. */
        proven_size_t at = (flen > 0 && (fbuf[0] == '-' || fbuf[0] == '+' || fbuf[0] == ' ')) ? 1u : 0u;
        char c0 = at < flen ? fbuf[at] : '0';
        if (spec.fill == '0' && (c0 == 'i' || c0 == 'n' || c0 == 'I' || c0 == 'N')) spec.fill = ' ';
    }
    if (spec.fill == '0' && spec.align == '>' && spec.width > 0 &&
        (proven_size_t)spec.width > flen) {
        proven_size_t sign_len = (flen > 0 && (fbuf[0] == '-' || fbuf[0] == '+' || fbuf[0] == ' ')) ? 1u : 0u;
        if (sign_len) proven_fmt_append_byte(ctx, (proven_u8)fbuf[0]);
        proven_append_padding(ctx, '0', spec.width - (int)flen);
        proven_fmt_append_view(ctx, (proven_u8str_view_t){ (const proven_u8 *)fbuf + sign_len, flen - sign_len });
        return;
    }

    proven_render_with_spec(ctx, fbuf, flen, spec);
    return;
}
#endif
