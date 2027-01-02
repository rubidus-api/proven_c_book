/* SPDX-License-Identifier: MIT */
/* NFC and NFD (UAX #15, D-56): a check that allocates nothing and a conversion that appends. */
#include "proven/unicode.h"
#include "proven/utf.h"
#include "proven/memory.h"
#include "proven_internal_memrange.h"
#include "proven_internal_unicode.h"
#define UNI_NORM
#include "unicode_tables.h"
#include "unicode_set.h"

enum { HS = 0xAC00, HL = 0x1100, HV = 0x1161, HT = 0x11A7, HLN = 19, HVN = 21, HTN = 28, HNN = HVN * HTN, HSN = HLN * HNN };

static unsigned uni_ccc(proven_u32 cp) {
    if (cp < 0x300 || cp >= UNI_CCC_LIMIT) return 0;
    return uni_ccc_class[(proven_size_t)uni_ccc_index[cp >> 6] << 6 | (cp & 63)];
}

/* The full canonical decomposition of cp into d (at most four), or 0 when it has none. */
static unsigned uni_decompose(proven_u32 cp, proven_u32 d[4]) {
    if (cp < 0xC0) return 0;
    if (cp >= HS && cp < HS + HSN) {
        const proven_u32 s = cp - HS;
        d[0] = HL + s / HNN;
        d[1] = HV + (s % HNN) / HTN;
        if (s % HTN == 0) return 2;
        d[2] = HT + s % HTN;
        return 3;
    }
    proven_size_t lo = 0, hi = sizeof uni_decomp_keys / sizeof uni_decomp_keys[0];
    while (lo < hi) {
        const proven_size_t mid = lo + (hi - lo) / 2;
        if (uni_decomp_keys[mid] < cp) lo = mid + 1; else hi = mid;
    }
    if (lo == sizeof uni_decomp_keys / sizeof uni_decomp_keys[0] || uni_decomp_keys[lo] != cp) return 0;
    const unsigned n = uni_decomp_vals[lo] & 7u;
    for (unsigned k = 0; k < n; ++k) d[k] = uni_decomp_pool[(uni_decomp_vals[lo] >> 3) + k];
    return n;
}

unsigned proven_uni_ccc_(proven_u32 cp) { return uni_ccc(cp); }
unsigned proven_uni_decompose_(proven_u32 cp, proven_u32 d[4]) { return uni_decompose(cp, d); }

/* The primary composite of a and b, or 0. */
static proven_u32 uni_compose(proven_u32 a, proven_u32 b) {
    if (a >= HL && a < HL + HLN && b >= HV && b < HV + HVN) return HS + ((a - HL) * HVN + (b - HV)) * HTN;
    if (a >= HS && a < HS + HSN && (a - HS) % HTN == 0 && b > HT && b < HT + HTN) return a + (b - HT);
    if (b < 0x300) return 0;
    const proven_u64 key = (proven_u64)a << 21 | b;
    proven_size_t lo = 0, hi = sizeof uni_comp_keys / sizeof uni_comp_keys[0];
    while (lo < hi) {
        const proven_size_t mid = lo + (hi - lo) / 2;
        if (uni_comp_keys[mid] < key) lo = mid + 1; else hi = mid;
    }
    return lo < sizeof uni_comp_keys / sizeof uni_comp_keys[0] && uni_comp_keys[lo] == key ? uni_comp_vals[lo] : 0;
}

// ------------------------------------------------------------------------------------- the checks

static proven_u32 uni_at(proven_u8str_view_t t, proven_size_t pos, proven_size_t *len) {
    const proven_utf8_char_t c = proven_utf8_decode_next(t, pos);
    *len = c.len;
    return c.cp;
}

bool proven_u8str_view_is_nfd(proven_u8str_view_t text) {
    if (text.size > 0 && !text.ptr) return false;
    unsigned prev = 0;
    for (proven_size_t pos = 0; pos < text.size;) {
        const proven_utf8_char_t c = proven_utf8_decode_next(text, pos);
        if (c.err != PROVEN_OK) return false;
        pos += c.len;
        proven_u32 d[4];
        if (uni_decompose(c.cp, d)) return false;
        const unsigned cc = uni_ccc(c.cp);
        if (cc && prev > cc) return false;
        prev = cc;
    }
    return true;
}

/*
 * NFC without a buffer. Once no code point is NFC_QC=No and every run of marks is in canonical order,
 * what is left to decompose is a starter whose decomposition is a starter, perhaps more starters, and
 * marks in order; the NFD of the text is then each such decomposition's marks merged with the marks
 * that follow it in the text, both already sorted. That stream is made here a code point at a time,
 * the composition of UAX #15 is run over it with only the pending starter and the last class kept, and
 * every code point it settles is compared with the text's. The text is in NFC when they all agree.
 */
typedef struct {
    proven_u8str_view_t t;
    proven_size_t in;              /* the next byte the decomposed stream reads */
    proven_u32 d[4];               /* the current decomposition: d[at..mid) before its marks, d[mid..n) its marks */
    unsigned at, mid, n;
} uni_nfd_stream_t;

static bool uni_nfd_next(uni_nfd_stream_t *s, proven_u32 *out) {
    if (s->at < s->mid) { *out = s->d[s->at++]; return true; }
    if (s->at < s->n) {
        if (s->in < s->t.size) {
            proven_size_t len;
            const proven_u32 cp = uni_at(s->t, s->in, &len);
            const unsigned cc = uni_ccc(cp);
            if (cc && cc < uni_ccc(s->d[s->at])) { s->in += len; *out = cp; return true; }
        }
        *out = s->d[s->at++];
        return true;
    }
    if (s->in >= s->t.size) return false;
    proven_size_t len;
    const proven_u32 cp = uni_at(s->t, s->in, &len);
    s->in += len;
    unsigned n = uni_decompose(cp, s->d);
    if (!n) { s->d[0] = cp; n = 1; }
    unsigned mid = n;
    while (mid > 1 && uni_ccc(s->d[mid - 1])) --mid;
    s->at = 1; s->mid = mid; s->n = n;
    *out = s->d[0];
    return true;
}

bool proven_u8str_view_is_nfc(proven_u8str_view_t text) {
    if (text.size > 0 && !text.ptr) return false;
    unsigned prev = 0;
    bool simple = true;
    for (proven_size_t pos = 0; pos < text.size;) {
        const proven_utf8_char_t c = proven_utf8_decode_next(text, pos);
        if (c.err != PROVEN_OK) return false;
        pos += c.len;
        if (c.cp < 0x300) { prev = 0; continue; }
        if (uni_in(&uni_nfc_no, c.cp)) return false;
        if (uni_in(&uni_nfc_maybe, c.cp)) simple = false;
        const unsigned cc = uni_ccc(c.cp);
        if (cc && prev > cc) return false;
        prev = cc;
    }
    if (simple) return true;                       /* Quick_Check said yes throughout */
    uni_nfd_stream_t s = { .t = text };
    proven_size_t cmp = 0, st_at = 0;              /* the next byte to compare with; where the starter is */
    proven_u32 st = 0;
    bool have_st = false;
    int last = -1;                                 /* the class of the last code point kept after the starter; -1 none */
    proven_u32 cp;
    while (uni_nfd_next(&s, &cp)) {
        const unsigned cc = uni_ccc(cp);
        if (have_st && (last == -1 || (last != 0 && (unsigned)last < cc))) {
            const proven_u32 p = uni_compose(st, cp);
            if (p) { st = p; continue; }
        }
        proven_size_t len;
        if (cmp >= text.size) return false;
        const proven_u32 here = uni_at(text, cmp, &len);
        if (cc == 0) {
            if (have_st && uni_at(text, st_at, &(proven_size_t){ 0 }) != st) return false;
            st = cp; st_at = cmp; have_st = true; last = -1;
        } else {
            if (here != cp) return false;
            last = (int)cc;
        }
        cmp += len;
    }
    if (have_st && uni_at(text, st_at, &(proven_size_t){ 0 }) != st) return false;
    return cmp == text.size;
}

// ------------------------------------------------------------------------------------- the conversion

/* The code points of the text not yet written: whole segments, decomposed. */
typedef struct {
    proven_allocator_t alloc;
    proven_u32 *p, *aux;
    proven_size_t n, cap, aux_cap;
    proven_u32 small[64];
} uni_buf_t;

static proven_err_t uni_push(uni_buf_t *b, proven_u32 cp) {
    if (b->n == b->cap) {
        proven_size_t cap, bytes, old;
        if (PROVEN_CKD_MUL(&cap, b->cap, 2) || PROVEN_CKD_MUL(&bytes, cap, sizeof *b->p)) return PROVEN_ERR_OVERFLOW;
        if (!proven_alloc_is_valid(b->alloc)) return PROVEN_ERR_INVALID_ARG;
        if (b->p == b->small) {
            const proven_result_mem_mut_t r = b->alloc.alloc_fn(b->alloc.ctx, bytes, alignof(proven_u32));
            if (r.err != PROVEN_OK) return r.err;
            for (proven_size_t k = 0; k < b->n; ++k) ((proven_u32 *)r.value.ptr)[k] = b->p[k];
            b->p = (proven_u32 *)r.value.ptr;
        } else {
            old = b->cap * sizeof *b->p;
            const proven_result_mem_mut_t r = b->alloc.realloc_fn(b->alloc.ctx, b->p, old, bytes, alignof(proven_u32));
            if (r.err != PROVEN_OK) return r.err;
            b->p = (proven_u32 *)r.value.ptr;
        }
        b->cap = cap;
    }
    b->p[b->n++] = cp;
    return PROVEN_OK;
}

/* Sort p[lo..hi) stably by class: a straight insertion for a short run, a merge beyond. */
static proven_err_t uni_sort_run(uni_buf_t *b, proven_size_t lo, proven_size_t hi) {
    proven_u32 *p = b->p;
    if (hi - lo <= 32) {
        for (proven_size_t k = lo + 1; k < hi; ++k) {
            const proven_u32 x = p[k];
            const unsigned cx = uni_ccc(x);
            proven_size_t j = k;
            while (j > lo && uni_ccc(p[j - 1]) > cx) { p[j] = p[j - 1]; --j; }
            p[j] = x;
        }
        return PROVEN_OK;
    }
    const proven_size_t n = hi - lo;
    if (b->aux_cap < n) {
        proven_size_t bytes;
        if (PROVEN_CKD_MUL(&bytes, n, sizeof *b->aux)) return PROVEN_ERR_OVERFLOW;
        if (!proven_alloc_is_valid(b->alloc)) return PROVEN_ERR_INVALID_ARG;
        const proven_result_mem_mut_t r = b->aux
            ? b->alloc.realloc_fn(b->alloc.ctx, b->aux, b->aux_cap * sizeof *b->aux, bytes, alignof(proven_u32))
            : b->alloc.alloc_fn(b->alloc.ctx, bytes, alignof(proven_u32));
        if (r.err != PROVEN_OK) return r.err;
        b->aux = (proven_u32 *)r.value.ptr;
        b->aux_cap = n;
    }
    proven_u32 *src = p + lo, *dst = b->aux;
    for (proven_size_t w = 1; w < n; w *= 2) {
        for (proven_size_t s = 0; s < n; s += 2 * w) {
            const proven_size_t m = s + w < n ? s + w : n, e = s + 2 * w < n ? s + 2 * w : n;
            proven_size_t i = s, j = m, k = s;
            while (i < m && j < e) dst[k++] = uni_ccc(src[j]) < uni_ccc(src[i]) ? src[j++] : src[i++];
            while (i < m) dst[k++] = src[i++];
            while (j < e) dst[k++] = src[j++];
        }
        proven_u32 *t = src; src = dst; dst = t;
    }
    if (src != p + lo) for (proven_size_t k = 0; k < n; ++k) p[lo + k] = src[k];
    return PROVEN_OK;
}

/* Put each run of marks in canonical order, then, for NFC, compose in place. */
static proven_err_t uni_settle(uni_buf_t *b, bool compose) {
    for (proven_size_t k = 0; k < b->n;) {
        if (!uni_ccc(b->p[k])) { ++k; continue; }
        proven_size_t e = k;
        while (e < b->n && uni_ccc(b->p[e])) ++e;
        const proven_err_t err = uni_sort_run(b, k, e);
        if (err != PROVEN_OK) return err;
        k = e;
    }
    if (!compose) return PROVEN_OK;
    proven_size_t out = 0, st = 0;
    bool have_st = false;
    int last = -1;
    for (proven_size_t k = 0; k < b->n; ++k) {
        const proven_u32 cp = b->p[k];
        const unsigned cc = uni_ccc(cp);
        if (have_st && (last == -1 || (last != 0 && (unsigned)last < cc))) {
            const proven_u32 c = uni_compose(b->p[st], cp);
            if (c) { b->p[st] = c; continue; }
        }
        if (cc == 0) { st = out; have_st = true; last = -1; }
        else last = (int)cc;
        b->p[out++] = cp;
    }
    b->n = out;
    return PROVEN_OK;
}

static proven_err_t uni_write(proven_allocator_t alloc, proven_u8str_t *str, const proven_u32 *p, proven_size_t n) {
    proven_byte_t tmp[256];
    proven_size_t used = 0;
    for (proven_size_t k = 0; k < n; ++k) {
        if (used > sizeof tmp - 4) {
            const proven_err_t e = proven_u8str_append_grow(alloc, str, (proven_u8str_view_t){ tmp, used });
            if (e != PROVEN_OK) return e;
            used = 0;
        }
        used += proven_utf8_encode_one(p[k], tmp + used);
    }
    return used ? proven_u8str_append_grow(alloc, str, (proven_u8str_view_t){ tmp, used }) : PROVEN_OK;
}

static proven_err_t uni_normalize(proven_allocator_t alloc, proven_u8str_t *str, proven_u8str_view_t text, bool compose) {
    uni_buf_t b = { .alloc = alloc, .cap = 64 };
    b.p = b.small;
    proven_err_t e = PROVEN_OK;
    for (proven_size_t pos = 0; pos < text.size && e == PROVEN_OK;) {
        const proven_utf8_char_t c = proven_utf8_decode_next(text, pos);
        pos += c.len;
        proven_u32 d[4];
        unsigned n = uni_decompose(c.cp, d);
        if (!n) { d[0] = c.cp; n = 1; }
        for (unsigned k = 0; k < n && e == PROVEN_OK; ++k) {
            /* A starter ends the segment before it: settle that and write it, keeping back, for NFC, a
             * last starter that nothing followed, which the next may still compose with. */
            if (!uni_ccc(d[k]) && b.n > 0) {
                e = uni_settle(&b, compose);
                if (e != PROVEN_OK) break;
                const proven_size_t keep = compose && !uni_ccc(b.p[b.n - 1]) ? 1 : 0;
                e = uni_write(alloc, str, b.p, b.n - keep);
                if (e != PROVEN_OK) break;
                if (keep) b.p[0] = b.p[b.n - 1];
                b.n = keep;
            }
            e = uni_push(&b, d[k]);
        }
    }
    if (e == PROVEN_OK && b.n > 0) {
        e = uni_settle(&b, compose);
        if (e == PROVEN_OK) e = uni_write(alloc, str, b.p, b.n);
    }
    if (b.p != b.small) alloc.free_fn(alloc.ctx, b.p);
    if (b.aux) alloc.free_fn(alloc.ctx, b.aux);
    return e;
}

static proven_err_t uni_append_form(proven_allocator_t alloc, proven_u8str_t *str, proven_u8str_view_t text, bool compose) {
    if (!str || (text.size > 0 && !text.ptr)) return PROVEN_ERR_INVALID_ARG;
    if (text.size > 0 && proven_range_overlaps(str->internal.ptr, str->internal.cap, text.ptr, text.size)) return PROVEN_ERR_INVALID_ARG;
    if (proven_utf8_validate(text, (proven_size_t *)0) != PROVEN_OK) return PROVEN_ERR_INVALID_ENCODING;
    if (text.size == 0) return proven_u8str_append_grow(alloc, str, (proven_u8str_view_t){ 0 });
    if (compose ? proven_u8str_view_is_nfc(text) : proven_u8str_view_is_nfd(text)) return proven_u8str_append_grow(alloc, str, text);
    const proven_size_t was = str->internal.len;
    const proven_err_t e = uni_normalize(alloc, str, text, compose);
    if (e != PROVEN_OK && str->internal.ptr) {          /* all or nothing */
        str->internal.len = was;
    }
    return e;
}

proven_err_t proven_u8str_append_nfc(proven_allocator_t alloc, proven_u8str_t *str, proven_u8str_view_t text) { return uni_append_form(alloc, str, text, true); }
proven_err_t proven_u8str_append_nfd(proven_allocator_t alloc, proven_u8str_t *str, proven_u8str_view_t text) { return uni_append_form(alloc, str, text, false); }
