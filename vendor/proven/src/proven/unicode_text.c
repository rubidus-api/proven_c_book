/* SPDX-License-Identifier: MIT */
#include "proven/unicode.h"
#include "proven/utf.h"
#include "proven/memory.h"
#include "proven_internal_memrange.h"
#define UNI_FULL
#include "unicode_tables.h"
#include "unicode_set.h"

/* What one code point becomes: none to three. */
typedef struct { proven_u32 cp[3]; int n; } uni_out_t;

static const uni_full_t *uni_full(const uni_full_t *t, proven_size_t n, proven_u32 cp) {
    proven_size_t lo = 0, hi = n;
    while (lo < hi) {
        const proven_size_t mid = lo + (hi - lo) / 2;
        if (t[mid].cp < cp) lo = mid + 1; else hi = mid;
    }
    return lo < n && t[lo].cp == cp ? &t[lo] : (const uni_full_t *)0;
}
#define FULL(t, cp) uni_full(t, sizeof t / sizeof t[0], cp)

static void uni_one(uni_out_t *o, proven_u32 cp) { o->cp[0] = cp; o->n = 1; }
static void uni_three(uni_out_t *o, const uni_full_t *f) {
    for (o->n = 0; o->n < 3 && f->to[o->n]; o->n++) o->cp[o->n] = f->to[o->n];
}

static void uni_fold_one(uni_out_t *o, proven_u32 cp) {
    const uni_full_t *f = cp < 0x80 ? (const uni_full_t *)0 : FULL(uni_full_fold, cp);
    if (f) uni_three(o, f); else uni_one(o, proven_cp_fold(cp));
}

/* The contexts of SpecialCasing.txt, as The Unicode Standard section 3.13 defines them. The text is well
 * formed. Those that look back are kept as the text is walked (uni_back_t), so that no text takes
 * more than one look back a code point; those that look ahead stop at the first that decides. */
typedef struct {
    bool cased;                /* a cased letter, then nothing but case-ignorable ones */
    bool soft_dotted;          /* a soft-dotted letter, then nothing of class 0 or 230 */
    bool after_i;              /* an I, then nothing of class 0 or 230 */
} uni_back_t;

static void uni_pass(uni_back_t *b, proven_u32 cp) {
    if (!uni_in(&uni_case_ignorable, cp)) b->cased = uni_in(&uni_cased, cp);
    else if (uni_in(&uni_cased, cp)) b->cased = true;
    const bool stop = !uni_in(&uni_ccc_not0, cp) || uni_in(&uni_ccc_above, cp);
    if (stop) {
        b->soft_dotted = uni_in_ranges(uni_soft_dotted, sizeof uni_soft_dotted / sizeof uni_soft_dotted[0], cp);
        b->after_i = cp == 'I';
    }
}

/* Is a cased letter next, past the case-ignorable ones? */
static bool uni_cased_ahead(proven_u8str_view_t t, proven_size_t pos) {
    while (pos < t.size) {
        const proven_utf8_char_t c = proven_utf8_decode_next(t, pos);
        if (uni_in(&uni_cased, c.cp)) return true;             /* also one that is case-ignorable too */
        if (!uni_in(&uni_case_ignorable, c.cp)) return false;
        pos += c.len;
    }
    return false;
}

/* Does one of class 230 follow - U+0307, with `dot` - before any of class 0? (More_Above, Before_Dot) */
static bool uni_above_ahead(proven_u8str_view_t t, proven_size_t pos, bool dot) {
    while (pos < t.size) {
        const proven_utf8_char_t c = proven_utf8_decode_next(t, pos);
        if (c.cp == 0x307 && dot) return true;
        if (uni_in(&uni_ccc_above, c.cp)) return !dot;
        if (!uni_in(&uni_ccc_not0, c.cp)) return false;
        pos += c.len;
    }
    return false;
}

typedef enum { UNI_LOWER, UNI_UPPER, UNI_FOLD } uni_op_t;

/* `cp` ends at t[pos); `b` is what came before it. */
static void uni_map_one(uni_out_t *o, uni_op_t op, proven_case_t rules, proven_u8str_view_t t, proven_size_t pos, const uni_back_t *b, proven_u32 cp) {
    if (op == UNI_FOLD) { uni_fold_one(o, cp); return; }
    if (op == UNI_UPPER) {
        if (rules == PROVEN_CASE_TURKIC && cp == 'i') { uni_one(o, 0x130); return; }
        if (rules == PROVEN_CASE_LITHUANIAN && cp == 0x307 && b->soft_dotted) { o->n = 0; return; }
        const uni_full_t *f = cp < 0x80 ? (const uni_full_t *)0 : FULL(uni_full_upper, cp);
        if (f) uni_three(o, f); else uni_one(o, proven_cp_to_upper(cp));
        return;
    }
    if (cp == 0x3a3) { uni_one(o, b->cased && !uni_cased_ahead(t, pos) ? 0x3c2 : 0x3c3); return; }
    if (rules == PROVEN_CASE_TURKIC) {
        if (cp == 0x130) { uni_one(o, 'i'); return; }
        if (cp == 0x307 && b->after_i) { o->n = 0; return; }
        if (cp == 'I' && !uni_above_ahead(t, pos, true)) { uni_one(o, 0x131); return; }
    } else if (rules == PROVEN_CASE_LITHUANIAN) {
        if ((cp == 'I' || cp == 'J' || cp == 0x12e) && uni_above_ahead(t, pos, false)) {
            o->cp[0] = proven_cp_to_lower(cp); o->cp[1] = 0x307; o->n = 2;
            return;
        }
        if (cp == 0xcc || cp == 0xcd || cp == 0x128) {
            o->cp[0] = 'i'; o->cp[1] = 0x307; o->cp[2] = cp == 0xcc ? 0x300 : cp == 0xcd ? 0x301 : 0x303; o->n = 3;
            return;
        }
    }
    const uni_full_t *f = cp < 0x80 ? (const uni_full_t *)0 : FULL(uni_full_lower, cp);
    if (f) uni_three(o, f); else uni_one(o, proven_cp_to_lower(cp));
}

/* The whole text: its length in *need (out NULL), or written to out, which has room. */
static proven_err_t uni_run_text(uni_op_t op, proven_case_t rules, proven_u8str_view_t t, proven_byte_t *out, proven_size_t *need) {
    proven_size_t n = 0;
    uni_back_t b = { false, false, false };
    for (proven_size_t pos = 0; pos < t.size;) {
        const proven_utf8_char_t c = proven_utf8_decode_next(t, pos);
        if (c.err != PROVEN_OK) return PROVEN_ERR_INVALID_ENCODING;
        pos += c.len;
        uni_out_t o;
        uni_map_one(&o, op, rules, t, pos, &b, c.cp);
        if (op != UNI_FOLD) uni_pass(&b, c.cp);
        for (int i = 0; i < o.n; ++i) {
            proven_byte_t e[4];
            const proven_size_t k = proven_utf8_encode_one(o.cp[i], e);
            if (out) for (proven_size_t j = 0; j < k; ++j) out[n + j] = e[j];
            if (PROVEN_CKD_ADD(&n, n, k)) return PROVEN_ERR_OVERFLOW;
        }
    }
    *need = n;
    return PROVEN_OK;
}

static proven_err_t uni_append(uni_op_t op, proven_case_t rules, proven_allocator_t alloc, proven_u8str_t *str, proven_u8str_view_t text) {
    if (!str || (text.size > 0 && !text.ptr) || (unsigned)rules > PROVEN_CASE_LITHUANIAN) return PROVEN_ERR_INVALID_ARG;
    if (text.size > 0 && proven_range_overlaps(str->internal.ptr, str->internal.cap, text.ptr, text.size)) return PROVEN_ERR_INVALID_ARG;
    proven_size_t need = 0, required;
    proven_err_t e = uni_run_text(op, rules, text, (proven_byte_t *)0, &need);
    if (e != PROVEN_OK) return e;
    if (need == 0) return proven_u8str_append_grow(alloc, str, (proven_u8str_view_t){ 0 });
    if (PROVEN_CKD_ADD(&required, str->internal.len, need) || PROVEN_CKD_ADD(&required, required, 1)) return PROVEN_ERR_OVERFLOW;
    if (required > str->internal.cap) {
        proven_size_t cap = str->internal.cap ? str->internal.cap : 16;
        while (cap < required) if (PROVEN_CKD_MUL(&cap, cap, 2)) { cap = required; break; }
        e = proven_u8str_reserve(alloc, str, cap);
        if (e != PROVEN_OK) return e;
    }
    proven_size_t wrote = 0;
    e = uni_run_text(op, rules, text, str->internal.ptr + str->internal.len, &wrote);
    if (e != PROVEN_OK || wrote != need) return PROVEN_ERR_INVALID_STATE;      /* measured above */
    str->internal.len += need;
    str->internal.ptr[str->internal.len] = 0;
    return PROVEN_OK;
}

proven_err_t proven_u8str_append_lower(proven_allocator_t alloc, proven_u8str_t *str, proven_u8str_view_t text, proven_case_t rules) { return uni_append(UNI_LOWER, rules, alloc, str, text); }
proven_err_t proven_u8str_append_upper(proven_allocator_t alloc, proven_u8str_t *str, proven_u8str_view_t text, proven_case_t rules) { return uni_append(UNI_UPPER, rules, alloc, str, text); }
proven_err_t proven_u8str_append_fold(proven_allocator_t alloc, proven_u8str_t *str, proven_u8str_view_t text) { return uni_append(UNI_FOLD, PROVEN_CASE_ROOT, alloc, str, text); }

/* A text's folded code points, one at a time. */
typedef struct { proven_u8str_view_t t; proven_size_t pos; uni_out_t o; int at; } uni_walk_t;

static bool uni_next(uni_walk_t *w, proven_u32 *cp) {
    while (w->at == w->o.n) {
        if (w->pos >= w->t.size) return false;
        const proven_utf8_char_t c = proven_utf8_decode_next(w->t, w->pos);
        w->at = 0;
        if (c.err == PROVEN_OK) { uni_fold_one(&w->o, c.cp); w->pos += c.len; }
        else uni_one(&w->o, 0x80000000u | w->t.ptr[w->pos++]);      /* no code point: this byte, and the next begins again */
    }
    *cp = w->o.cp[w->at++];
    return true;
}

bool proven_u8str_view_eq_fold(proven_u8str_view_t a, proven_u8str_view_t b) {
    if ((a.size > 0 && !a.ptr) || (b.size > 0 && !b.ptr)) return false;
    uni_walk_t x = { .t = a }, y = { .t = b };
    for (;;) {
        proven_u32 p = 0, q = 0;
        const bool m = uni_next(&x, &p), n = uni_next(&y, &q);
        if (m != n) return false;
        if (!m) return true;
        if (p != q) return false;
    }
}
