/* SPDX-License-Identifier: MIT */
#include "number_internal.h"

/**
 * @file numfmt.c
 * @brief numfmt.h (RFC-0058): the ASCII digits made by the locale-independent writers, then the
 *        conventions put in; reading takes them out and hands ASCII to the parsers.
 */

#define V(s) { (const proven_byte_t *)(s), sizeof(s) - 1 }

const proven_numfmt_t proven_numfmt_c = { V("."), V(""), { 0 }, V("-"), { 0 }, 0 };
const proven_numfmt_t proven_numfmt_en = { V("."), V(","), { 3 }, V("-"), { 0 }, 0 };
const proven_numfmt_t proven_numfmt_de = { V(","), V("."), { 3 }, V("-"), { 0 }, 0 };
const proven_numfmt_t proven_numfmt_fr = { V(","), V("\xe2\x80\xaf"), { 3 }, V("-"), { 0 }, 0 };
const proven_numfmt_t proven_numfmt_ch = { V("."), V("\xe2\x80\x99"), { 3 }, V("-"), { 0 }, 0 };
const proven_numfmt_t proven_numfmt_in = { V("."), V(","), { 3, 2 }, V("-"), { 0 }, 0 };

typedef struct { proven_byte_t *p; proven_size_t cap, n; bool over; } out_t;

static void put(out_t *o, const proven_byte_t *s, proven_size_t n) {
    if (o->over || n > o->cap - o->n) { o->over = true; return; }
    for (proven_size_t i = 0; i < n; i++) o->p[o->n + i] = s[i];
    o->n += n;
}
static void put_view(out_t *o, proven_u8str_view_t v) { if (v.size) put(o, v.ptr, v.size); }

/* Whether a separator goes before digit `i` (from the left) of an integer part of `n` digits. */
static bool group_before(const proven_numfmt_t *f, proven_size_t n, proven_size_t i) {
    if (!f->group.size || !f->grouping[0] || i == 0 || n < (proven_size_t)f->grouping[0] + (f->min_grouping ? f->min_grouping : 1)) return false;
    proven_size_t from_right = n - i, edge = 0;
    for (int k = 0;; ) {
        const proven_u8 g = f->grouping[k];
        edge += g;
        if (edge == from_right) return true;
        if (edge > from_right) return false;
        if (k < 3 && f->grouping[k + 1]) k++;            /* else the last size repeats */
    }
}

/* ASCII digits in f's. */
static void put_digits(out_t *o, const proven_numfmt_t *f, const char *a, proven_size_t n) {
    const proven_size_t w = f->digits.size / 10;
    if (w == 0) { put(o, (const proven_byte_t *)a, n); return; }
    for (proven_size_t i = 0; i < n; i++) put(o, f->digits.ptr + (proven_size_t)(a[i] - '0') * w, w);
}

/* ASCII "[-]ddd[.ddd]" (or inf/nan) written with f's conventions. */
proven_err_t proven_localize(const proven_numfmt_t *f, const char *a, proven_size_t n, proven_mem_mut_t out, proven_size_t *written) {
    if (!f || !written || (!out.ptr && out.size)) return PROVEN_ERR_INVALID_ARG;
    out_t o = { out.ptr, out.size, 0, false };
    proven_size_t i = 0;
    if (i < n && a[i] == '-') { put_view(&o, f->minus); i++; }
    proven_size_t int_end = i;
    while (int_end < n && a[int_end] >= '0' && a[int_end] <= '9') int_end++;
    const proven_size_t digits = int_end - i;
    if (digits == 0) put(&o, (const proven_byte_t *)a + i, n - i);   /* inf, nan */
    else {
        for (proven_size_t k = 0; k < digits; k++) {
            if (group_before(f, digits, k)) put_view(&o, f->group);
            put_digits(&o, f, a + i + k, 1);
        }
        if (int_end < n && a[int_end] == '.') {
            put_view(&o, f->decimal);
            put_digits(&o, f, a + int_end + 1, n - int_end - 1);
        }
    }
    if (o.over) return PROVEN_ERR_OUT_OF_BOUNDS;
    *written = o.n;
    return PROVEN_OK;
}

proven_err_t proven_numfmt_u64(const proven_numfmt_t *f, proven_u64 v, proven_mem_mut_t out, proven_size_t *written) {
    char buf[24];
    proven_size_t n = 0;
    char rev[24];
    do { rev[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    for (proven_size_t i = 0; i < n; i++) buf[i] = rev[n - 1 - i];
    return proven_localize(f, buf, n, out, written);
}

proven_err_t proven_numfmt_i64(const proven_numfmt_t *f, proven_i64 v, proven_mem_mut_t out, proven_size_t *written) {
    char buf[24];
    proven_u64 m = v < 0 ? (proven_u64)0 - (proven_u64)v : (proven_u64)v;
    char rev[24];
    proven_size_t n = 0, k = 0;
    do { rev[n++] = (char)('0' + m % 10); m /= 10; } while (m);
    if (v < 0) buf[k++] = '-';
    while (n) buf[k++] = rev[--n];
    return proven_localize(f, buf, k, out, written);
}
