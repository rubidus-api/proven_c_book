/* SPDX-License-Identifier: MIT */
#include "number_internal.h"
static bool at(proven_u8str_view_t s, proven_size_t i, proven_u8str_view_t w) {
    if (!w.size || w.size > s.size - i) return false;
    for (proven_size_t k = 0; k < w.size; k++) if (s.ptr[i + k] != w.ptr[k]) return false;
    return true;
}

/* The digit at i, f's or ASCII's, and how many bytes it has; -1: none. */
static int digit_at(const proven_numfmt_t *f, proven_u8str_view_t s, proven_size_t i, proven_size_t *width) {
    if (i >= s.size) return -1;
    *width = 1;
    if (s.ptr[i] >= '0' && s.ptr[i] <= '9') return s.ptr[i] - '0';
    const proven_size_t w = f->digits.size / 10;
    *width = w;
    for (int d = 0; w && d < 10; d++) if (at(s, i, (proven_u8str_view_t){ f->digits.ptr + (proven_size_t)d * w, w })) return d;
    return -1;
}

/* The number at the front of s with f's conventions, as ASCII in buf: its length, and the bytes
 * of s taken. 0 when there is none or it is longer than the buffer. */
proven_size_t proven_delocalize(const proven_numfmt_t *f, proven_u8str_view_t s, bool frac_ok, char *buf, proven_size_t cap, proven_size_t *taken) {
    if (!s.ptr) s.size = 0;
    proven_size_t i = 0, n = 0;
    if (i < s.size && s.ptr[i] == '+') i++;
    else if (at(s, i, f->minus)) { buf[n++] = '-'; i += f->minus.size; }
    else if (i < s.size && s.ptr[i] == '-') { buf[n++] = '-'; i++; }
    const proven_size_t first = n;
    proven_size_t w = 0;
    int d;
    for (;;) {
        if ((d = digit_at(f, s, i, &w)) >= 0) {
            if (n + 1 >= cap) return 0;
            buf[n++] = (char)('0' + d);
            i += w;
        } else if (n > first && at(s, i, f->group) && digit_at(f, s, i + f->group.size, &w) >= 0) {
            i += f->group.size;                           /* a separator between two digits */
        } else break;
    }
    if (n == first) return 0;
    if (frac_ok && at(s, i, f->decimal) && digit_at(f, s, i + f->decimal.size, &w) >= 0) {
        i += f->decimal.size;
        buf[n++] = '.';
        while ((d = digit_at(f, s, i, &w)) >= 0) {
            if (n + 1 >= cap) return 0;
            buf[n++] = (char)('0' + d);
            i += w;
        }
    }
    *taken = i;
    return n;
}

proven_err_t proven_numfmt_parse_i64(const proven_numfmt_t *f, proven_u8str_view_t s, proven_size_t *used, proven_i64 *out) {
    if (!f || !out) return PROVEN_ERR_INVALID_ARG;
    char buf[64];
    proven_size_t taken = 0;
    const proven_size_t n = proven_delocalize(f, s, false, buf, sizeof buf, &taken);
    if (!n) return PROVEN_ERR_INVALID_ARG;
    if (!used && taken != s.size) return PROVEN_ERR_INVALID_ARG;
    proven_i64 v;
    const proven_err_t e = proven_u8str_view_parse_i64((proven_u8str_view_t){ (const proven_byte_t *)buf, n }, 10, NULL, &v);
    if (e != PROVEN_OK) return e;
    if (used) *used = taken;
    *out = v;
    return PROVEN_OK;
}
