/* SPDX-License-Identifier: MIT */
/*
 * Lua 5.4 byte pattern matcher for proven_fmt (RFC-0075 phase 3).
 *
 * Written from scratch to match Lua 5.4 syntax and matching rules without copying
 * lstrlib.c or depending on hosted C runtime headers (<ctype.h>, <string.h>).
 */

#include "proven/luapat.h"
#include "proven/error.h"
#include "proven/memory.h"

#define LP_CAP_UNFINISHED (-1)
#define LP_CAP_POSITION   (-2)

typedef struct {
    const proven_byte_t *init;
    proven_ptrdiff_t     len;
} lp_cap_t;

typedef struct {
    const proven_byte_t *src_init;
    const proven_byte_t *src_end;
    const proven_byte_t *p_end;
    proven_u64           steps;
    proven_u64           max_steps;
    unsigned             depth;
    int                  level;
    lp_cap_t             cap[PROVEN_LUAPAT_CAPTURES_MAX];
} lp_state_t;

typedef struct {
    const proven_byte_t *res;
    proven_err_t         err;
} lp_res_t;

static inline bool lp_is_digit(proven_byte_t c) { return c >= '0' && c <= '9'; }
static inline bool lp_is_lower(proven_byte_t c) { return c >= 'a' && c <= 'z'; }
static inline bool lp_is_upper(proven_byte_t c) { return c >= 'A' && c <= 'Z'; }
static inline bool lp_is_alpha(proven_byte_t c) { return lp_is_lower(c) || lp_is_upper(c); }
static inline proven_byte_t lp_tolower(proven_byte_t c) { return lp_is_upper(c) ? (proven_byte_t)(c + ('a' - 'A')) : c; }

static inline bool lp_is_special(proven_byte_t c) {
    switch (c) {
        case '^': case '$': case '*': case '+': case '?':
        case '.': case '(': case '[': case '%': case '-':
            return true;
        default:
            return false;
    }
}

static proven_u64 lp_effective_steps(proven_size_t slen, proven_u64 max_steps) {
    if (max_steps != PROVEN_LUAPAT_STEPS_AUTO) return max_steps;
    proven_u64 a = (proven_u64)slen;
    proven_u64 plus = 0;
    if (PROVEN_CKD_ADD(&plus, a, 1u)) return UINT64_MAX;
    proven_u64 prod = 0;
    if (PROVEN_CKD_MUL(&prod, plus, 1000u)) return UINT64_MAX;
    return prod;
}

static bool lp_match_class(proven_byte_t c, proven_byte_t cl) {
    bool res = false;
    switch (lp_tolower(cl)) {
        case 'a': res = lp_is_alpha(c); break;
        case 'c': res = (c < 0x20u || c == 0x7fu); break;
        case 'd': res = lp_is_digit(c); break;
        case 'g': res = (c >= 0x21u && c <= 0x7eu); break;
        case 'l': res = lp_is_lower(c); break;
        case 'p':
            res = (c >= 0x21u && c <= 0x2fu) || (c >= 0x3au && c <= 0x40u) ||
                  (c >= 0x5bu && c <= 0x60u) || (c >= 0x7bu && c <= 0x7eu);
            break;
        case 's':
            res = (c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r');
            break;
        case 'u': res = lp_is_upper(c); break;
        case 'w': res = lp_is_alpha(c) || lp_is_digit(c); break;
        case 'x':
            res = lp_is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
            break;
        case 'z': res = (c == 0); break;
        default: return (cl == c);
    }
    return lp_is_lower(cl) ? res : !res;
}

static bool lp_match_bracket_class(proven_byte_t c, const proven_byte_t *p, const proven_byte_t *ec) {
    bool sig = true;
    const proven_byte_t *last = ec - 1;
    if (p + 1 < last && p[1] == '^') {
        sig = false;
        ++p;
    }
    while (++p < last) {
        if (*p == '%') {
            ++p;
            if (p < last && lp_match_class(c, *p)) return sig;
        } else if (p + 2 < last && p[1] == '-') {
            proven_byte_t lo = *p;
            p += 2;
            if (lo <= c && c <= *p) return sig;
        } else if (*p == c) {
            return sig;
        }
    }
    return !sig;
}

static bool lp_single_match(const lp_state_t *ms, const proven_byte_t *s,
                            const proven_byte_t *p, const proven_byte_t *ep) {
    if (s >= ms->src_end) return false;
    proven_byte_t c = *s;
    switch (*p) {
        case '.': return true;
        case '%': return lp_match_class(c, p[1]);
        case '[': return lp_match_bracket_class(c, p, ep);
        default:  return (*p == c);
    }
}

/* An empty view may have no pointer. The matcher needs one: it steps along the bytes, and a NULL result is "no match". */
static proven_u8str_view_t lp_view(proven_u8str_view_t v) {
    static const proven_byte_t none[1] = { 0 };
    return v.ptr ? v : (proven_u8str_view_t){ none, 0 };
}

/* Validate pattern upfront so malformed patterns fail regardless of subject text. */
static proven_err_t lp_validate_impl(proven_u8str_view_t pat, proven_size_t *out_ncaps) {
    if (pat.size > 0 && !pat.ptr) return PROVEN_ERR_INVALID_ARG;
    pat = lp_view(pat);
    const proven_byte_t *p = pat.ptr;
    const proven_byte_t *p_end = pat.ptr + pat.size;

    proven_size_t ncaps = 0;
    proven_size_t open_stack[PROVEN_LUAPAT_CAPTURES_MAX];
    bool cap_closed[PROVEN_LUAPAT_CAPTURES_MAX];
    proven_size_t depth = 0;

    for (proven_size_t i = 0; i < PROVEN_LUAPAT_CAPTURES_MAX; ++i) cap_closed[i] = false;

    while (p < p_end) {
        proven_byte_t ch = *p;
        if (ch == '(') {
            if (ncaps >= PROVEN_LUAPAT_CAPTURES_MAX) return PROVEN_ERR_LIMIT;
            open_stack[depth++] = ncaps++;
            ++p;
            continue;
        }
        if (ch == ')') {
            if (depth == 0) return PROVEN_ERR_INVALID_FORMAT;
            proven_size_t id = open_stack[--depth];
            cap_closed[id] = true;
            ++p;
            continue;
        }
        if (ch == '[') {
            ++p;
            if (p < p_end && *p == '^') ++p;
            if (p >= p_end) return PROVEN_ERR_INVALID_FORMAT;
            do {
                if (*p == '%') {
                    ++p;
                    if (p >= p_end) return PROVEN_ERR_INVALID_FORMAT;
                }
                ++p;
            } while (p < p_end && *p != ']');
            if (p >= p_end) return PROVEN_ERR_INVALID_FORMAT;
            ++p; /* skip ']' */
            if (p < p_end && (*p == '*' || *p == '+' || *p == '-' || *p == '?')) ++p;
            continue;
        }
        if (ch == '%') {
            if (p + 1 >= p_end) return PROVEN_ERR_INVALID_FORMAT;
            proven_byte_t next = p[1];
            if (next == 'b') {
                if (p + 3 >= p_end) return PROVEN_ERR_INVALID_FORMAT;
                p += 4;
                continue;
            }
            if (next == 'f') {
                p += 2;
                if (p >= p_end || *p != '[') return PROVEN_ERR_INVALID_FORMAT;
                ++p;
                if (p < p_end && *p == '^') ++p;
                if (p >= p_end) return PROVEN_ERR_INVALID_FORMAT;
                do {
                    if (*p == '%') {
                        ++p;
                        if (p >= p_end) return PROVEN_ERR_INVALID_FORMAT;
                    }
                    ++p;
                } while (p < p_end && *p != ']');
                if (p >= p_end) return PROVEN_ERR_INVALID_FORMAT;
                ++p;
                continue;
            }
            if (lp_is_digit(next)) {
                if (next == '0') return PROVEN_ERR_INVALID_FORMAT;
                proven_size_t idx = (proven_size_t)(next - '1');
                if (idx >= ncaps || !cap_closed[idx]) return PROVEN_ERR_INVALID_FORMAT;
                p += 2;
                continue;
            }
            p += 2;
            if (p < p_end && (*p == '*' || *p == '+' || *p == '-' || *p == '?')) ++p;
            continue;
        }
        ++p;
        if (p < p_end && (*p == '*' || *p == '+' || *p == '-' || *p == '?')) ++p;
    }

    if (depth != 0) return PROVEN_ERR_INVALID_FORMAT;
    if (out_ncaps) *out_ncaps = ncaps;
    return PROVEN_OK;
}

static lp_res_t lp_match(lp_state_t *ms, const proven_byte_t *s, const proven_byte_t *p);

static const proven_byte_t *lp_class_end(const lp_state_t *ms, const proven_byte_t *p) {
    if (p >= ms->p_end) return ms->p_end;
    switch (*p++) {
        case '%': return (p < ms->p_end) ? (p + 1) : ms->p_end;
        case '[': {
            if (p < ms->p_end && *p == '^') ++p;
            do {
                if (*p == '%' && p + 1 < ms->p_end) ++p;
                ++p;
            } while (p < ms->p_end && *p != ']');
            return (p < ms->p_end) ? (p + 1) : ms->p_end;
        }
        default:
            return p;
    }
}

static int lp_capture_to_close(const lp_state_t *ms) {
    for (int level = ms->level - 1; level >= 0; --level) {
        if (ms->cap[level].len == LP_CAP_UNFINISHED) return level;
    }
    return -1;
}

static int lp_check_capture(const lp_state_t *ms, int l) {
    int idx = l - '1';
    if (idx < 0 || idx >= ms->level || ms->cap[idx].len == LP_CAP_UNFINISHED) return -1;
    return idx;
}

/* Bytes read in one go cost a step for every 16, so that `max_steps` bounds the whole work. */
static bool lp_charge(lp_state_t *ms, proven_size_t bytes) {
    const proven_u64 cost = (proven_u64)(bytes / 16u);
    if (cost > ms->max_steps - ms->steps) return false;
    ms->steps += cost;
    return true;
}

static lp_res_t lp_match_balance(lp_state_t *ms, const proven_byte_t *s, const proven_byte_t *p) {
    if (s >= ms->src_end || p + 1 >= ms->p_end) return (lp_res_t){ NULL, PROVEN_OK };
    proven_byte_t b = p[0];
    proven_byte_t e = p[1];
    if (*s != b) return (lp_res_t){ NULL, PROVEN_OK };
    const proven_byte_t *const from = s;
    const proven_byte_t *res = NULL;
    proven_size_t cont = 1;
    while (++s < ms->src_end) {
        if (*s == e) {
            if (--cont == 0) { res = ++s; break; }
        } else if (*s == b) {
            ++cont;
        }
    }
    if (!lp_charge(ms, (proven_size_t)(s - from))) return (lp_res_t){ NULL, PROVEN_ERR_LIMIT };
    return (lp_res_t){ res, PROVEN_OK };
}

static lp_res_t lp_max_expand(lp_state_t *ms, const proven_byte_t *s,
                              const proven_byte_t *p, const proven_byte_t *ep) {
    proven_ptrdiff_t i = 0;
    while (lp_single_match(ms, s + i, p, ep)) {
        if (ms->steps >= ms->max_steps) return (lp_res_t){ NULL, PROVEN_ERR_LIMIT };
        ms->steps++;
        ++i;
    }
    while (i >= 0) {
        lp_res_t r = lp_match(ms, s + i, ep + 1);
        if (r.err != PROVEN_OK || r.res != NULL) return r;
        --i;
    }
    return (lp_res_t){ NULL, PROVEN_OK };
}

static lp_res_t lp_min_expand(lp_state_t *ms, const proven_byte_t *s,
                              const proven_byte_t *p, const proven_byte_t *ep) {
    for (;;) {
        lp_res_t r = lp_match(ms, s, ep + 1);
        if (r.err != PROVEN_OK || r.res != NULL) return r;
        if (lp_single_match(ms, s, p, ep)) {
            if (ms->steps >= ms->max_steps) return (lp_res_t){ NULL, PROVEN_ERR_LIMIT };
            ms->steps++;
            ++s;
        } else {
            return (lp_res_t){ NULL, PROVEN_OK };
        }
    }
}

static lp_res_t lp_start_capture(lp_state_t *ms, const proven_byte_t *s,
                                 const proven_byte_t *p, proven_ptrdiff_t what) {
    int level = ms->level;
    if (level >= (int)PROVEN_LUAPAT_CAPTURES_MAX) return (lp_res_t){ NULL, PROVEN_ERR_LIMIT };
    ms->cap[level].init = s;
    ms->cap[level].len = what;
    ms->level = level + 1;
    lp_res_t r = lp_match(ms, s, p);
    if (r.err == PROVEN_OK && r.res == NULL) {
        ms->level--;
    }
    return r;
}

static lp_res_t lp_end_capture(lp_state_t *ms, const proven_byte_t *s, const proven_byte_t *p) {
    int l = lp_capture_to_close(ms);
    if (l < 0) return (lp_res_t){ NULL, PROVEN_ERR_INVALID_FORMAT };
    ms->cap[l].len = s - ms->cap[l].init;
    lp_res_t r = lp_match(ms, s, p);
    if (r.err == PROVEN_OK && r.res == NULL) {
        ms->cap[l].len = LP_CAP_UNFINISHED;
    }
    return r;
}

static lp_res_t lp_match_capture(lp_state_t *ms, const proven_byte_t *s, int l) {
    int idx = lp_check_capture(ms, l);
    if (idx < 0 || ms->cap[idx].len == LP_CAP_POSITION) return (lp_res_t){ NULL, PROVEN_OK };
    proven_size_t len = (proven_size_t)ms->cap[idx].len;
    if ((proven_size_t)(ms->src_end - s) < len) return (lp_res_t){ NULL, PROVEN_OK };
    if (len == 0) return (lp_res_t){ s, PROVEN_OK };
    if (!lp_charge(ms, len)) return (lp_res_t){ NULL, PROVEN_ERR_LIMIT };
    const bool same = proven_u8str_view_eq((proven_u8str_view_t){ ms->cap[idx].init, len }, (proven_u8str_view_t){ s, len });
    return (lp_res_t){ same ? s + len : NULL, PROVEN_OK };
}

static lp_res_t lp_match(lp_state_t *ms, const proven_byte_t *s, const proven_byte_t *p) {
    if (ms->depth >= PROVEN_LUAPAT_DEPTH_MAX) return (lp_res_t){ NULL, PROVEN_ERR_LIMIT };
    ms->depth++;
    lp_res_t out = { NULL, PROVEN_OK };

init:
    if (ms->steps >= ms->max_steps) {
        out = (lp_res_t){ NULL, PROVEN_ERR_LIMIT };
        goto exit_depth;
    }
    ms->steps++;

    if (p < ms->p_end) {
        switch (*p) {
            case '(': {
                if (p + 1 < ms->p_end && p[1] == ')') {
                    out = lp_start_capture(ms, s, p + 2, LP_CAP_POSITION);
                } else {
                    out = lp_start_capture(ms, s, p + 1, LP_CAP_UNFINISHED);
                }
                goto exit_depth;
            }
            case ')': {
                out = lp_end_capture(ms, s, p + 1);
                goto exit_depth;
            }
            case '$': {
                if (p + 1 == ms->p_end) {
                    out.res = (s == ms->src_end) ? s : NULL;
                    goto exit_depth;
                }
                goto dflt;
            }
            case '%': {
                if (p + 1 >= ms->p_end) {
                    out = (lp_res_t){ NULL, PROVEN_ERR_INVALID_FORMAT };
                    goto exit_depth;
                }
                switch (p[1]) {
                    case 'b': {
                        const lp_res_t m = lp_match_balance(ms, s, p + 2);
                        if (m.err != PROVEN_OK || m.res == NULL) {
                            out = m;
                            goto exit_depth;
                        }
                        s = m.res;
                        p += 4;
                        goto init;
                    }
                    case 'f': {
                        p += 2;
                        const proven_byte_t *ep = lp_class_end(ms, p);
                        proven_byte_t prev = (s == ms->src_init) ? '\0' : s[-1];
                        proven_byte_t curr = (s == ms->src_end) ? '\0' : *s;
                        if (!lp_match_bracket_class(prev, p, ep) &&
                            lp_match_bracket_class(curr, p, ep)) {
                            p = ep;
                            goto init;
                        }
                        out.res = NULL;
                        goto exit_depth;
                    }
                    case '0': case '1': case '2': case '3': case '4':
                    case '5': case '6': case '7': case '8': case '9': {
                        const lp_res_t m = lp_match_capture(ms, s, p[1]);
                        if (m.err != PROVEN_OK || m.res == NULL) {
                            out = m;
                            goto exit_depth;
                        }
                        s = m.res;
                        p += 2;
                        goto init;
                    }
                    default:
                        goto dflt;
                }
            }
            default:
            dflt: {
                const proven_byte_t *ep = lp_class_end(ms, p);
                proven_byte_t q = (ep < ms->p_end) ? *ep : '\0';
                if (!lp_single_match(ms, s, p, ep)) {
                    if (q == '*' || q == '?' || q == '-') {
                        p = ep + 1;
                        goto init;
                    }
                    out.res = NULL;
                    goto exit_depth;
                }
                switch (q) {
                    case '?': {
                        lp_res_t r = lp_match(ms, s + 1, ep + 1);
                        if (r.err != PROVEN_OK || r.res != NULL) {
                            out = r;
                            goto exit_depth;
                        }
                        p = ep + 1;
                        goto init;
                    }
                    case '+':
                        ++s;
                        /* FALLTHROUGH */
                    case '*':
                        out = lp_max_expand(ms, s, p, ep);
                        goto exit_depth;
                    case '-':
                        out = lp_min_expand(ms, s, p, ep);
                        goto exit_depth;
                    default:
                        ++s;
                        p = ep;
                        goto init;
                }
            }
        }
    }
    out.res = s;

exit_depth:
    ms->depth--;
    return out;
}

static void lp_fill_caps(const lp_state_t *ms, proven_luapat_cap_t caps[PROVEN_LUAPAT_CAPTURES_MAX],
                         proven_size_t *ncaps) {
    proven_size_t n = (proven_size_t)ms->level;
    if (ncaps) *ncaps = n;
    if (!caps) return;
    for (proven_size_t i = 0; i < n; ++i) {
        if (ms->cap[i].len == LP_CAP_POSITION) {
            caps[i].start = (proven_size_t)(ms->cap[i].init - ms->src_init);
            caps[i].len = 0;
            caps[i].position = true;
        } else {
            caps[i].start = (proven_size_t)(ms->cap[i].init - ms->src_init);
            caps[i].len = (proven_size_t)ms->cap[i].len;
            caps[i].position = false;
        }
    }
}

/* True if the pattern can match ONLY starting with byte `pat[0]` (simple prefix skip). */
static bool lp_fixed_first_byte(proven_u8str_view_t pat, proven_byte_t *out_byte) {
    if (pat.size == 0) return false;
    proven_byte_t c = pat.ptr[0];
    if (lp_is_special(c)) return false;
    if (pat.size >= 2 && (pat.ptr[1] == '*' || pat.ptr[1] == '?' || pat.ptr[1] == '-')) return false;
    *out_byte = c;
    return true;
}

static proven_err_t lp_find_core(
    proven_u8str_view_t s,
    proven_u8str_view_t pat,
    proven_size_t init,
    proven_u64 max_steps,
    bool allow_anchor,
    bool *found,
    proven_size_t *start,
    proven_size_t *end,
    proven_luapat_cap_t caps[PROVEN_LUAPAT_CAPTURES_MAX],
    proven_size_t *ncaps) {
    *found = false;
    if (start) *start = 0;
    if (end) *end = 0;
    if (ncaps) *ncaps = 0;

    if (init > s.size) return PROVEN_OK;
    s = lp_view(s);
    pat = lp_view(pat);

    bool anchor = allow_anchor && pat.size > 0 && pat.ptr[0] == '^';
    const proven_byte_t *p = pat.ptr + (anchor ? 1u : 0u);
    const proven_byte_t *p_end = pat.ptr + pat.size;

    lp_state_t ms = {
        .src_init = s.ptr,
        .src_end = s.ptr + s.size,
        .p_end = p_end,
        .steps = 0,
        .max_steps = lp_effective_steps(s.size, max_steps),
        .depth = 0,
        .level = 0,
    };

    const proven_byte_t *s1 = s.ptr + init;
    proven_byte_t first_b = 0;
    proven_u8str_view_t unanchored = { p, (proven_size_t)(p_end - p) };
    bool use_prefix = !anchor && lp_fixed_first_byte(unanchored, &first_b);

    for (;;) {
        if (use_prefix) {
            while (s1 < ms.src_end && *s1 != first_b) ++s1;
            if (s1 >= ms.src_end) break;
        }
        ms.level = 0;
        lp_res_t r = lp_match(&ms, s1, p);
        if (r.err != PROVEN_OK) return r.err;
        if (r.res != NULL) {
            *found = true;
            if (start) *start = (proven_size_t)(s1 - ms.src_init);
            if (end) *end = (proven_size_t)(r.res - ms.src_init);
            lp_fill_caps(&ms, caps, ncaps);
            return PROVEN_OK;
        }
        if (anchor || s1 == ms.src_end) break;
        ++s1;
    }

    return PROVEN_OK;
}

proven_err_t proven_luapat_validate(proven_u8str_view_t pat) {
    return lp_validate_impl(pat, NULL);
}

proven_err_t proven_luapat_find(
    proven_u8str_view_t s,
    proven_u8str_view_t pat,
    proven_size_t init,
    proven_u64 max_steps,
    bool *found,
    proven_size_t *start,
    proven_size_t *end,
    proven_luapat_cap_t caps[PROVEN_LUAPAT_CAPTURES_MAX],
    proven_size_t *ncaps) {
    if (!found || (s.size > 0 && !s.ptr) || (pat.size > 0 && !pat.ptr)) {
        if (found) *found = false;
        return PROVEN_ERR_INVALID_ARG;
    }
    *found = false;
    proven_err_t err = lp_validate_impl(pat, NULL);
    if (err != PROVEN_OK) return err;
    return lp_find_core(s, pat, init, max_steps, true, found, start, end, caps, ncaps);
}

void proven_luapat_iter_init(
    proven_luapat_iter_t *it,
    proven_u8str_view_t s,
    proven_u8str_view_t pat,
    proven_u64 max_steps) {
    if (!it) return;
    it->s = s;
    it->pat = pat;
    it->max_steps = max_steps;
    it->pos = 0;
    it->last_match = 0;
    it->has_last_match = false;
    it->done = false;
    it->validated = false;
}

proven_err_t proven_luapat_iter_next(
    proven_luapat_iter_t *it,
    bool *found,
    proven_size_t *start,
    proven_size_t *end,
    proven_luapat_cap_t caps[PROVEN_LUAPAT_CAPTURES_MAX],
    proven_size_t *ncaps) {
    if (!it || !found || (it->s.size > 0 && !it->s.ptr) || (it->pat.size > 0 && !it->pat.ptr)) {
        if (found) *found = false;
        return PROVEN_ERR_INVALID_ARG;
    }
    *found = false;
    if (start) *start = 0;
    if (end) *end = 0;
    if (ncaps) *ncaps = 0;

    if (!it->validated) {
        proven_err_t err = lp_validate_impl(it->pat, NULL);
        if (err != PROVEN_OK) {
            it->done = true;
            return err;
        }
        it->validated = true;
    }
    if (it->done) return PROVEN_OK;
    it->s = lp_view(it->s);
    it->pat = lp_view(it->pat);

    lp_state_t ms = {
        .src_init = it->s.ptr,
        .src_end = it->s.ptr + it->s.size,
        .p_end = it->pat.ptr + it->pat.size,
        .steps = 0,
        .max_steps = lp_effective_steps(it->s.size, it->max_steps),
        .depth = 0,
        .level = 0,
    };

    /* Lua 5.4 gmatch treats leading '^' as a literal character (not an anchor). */
    const proven_byte_t *src = it->s.ptr + it->pos;
    for (;; ++src) {
        ms.level = 0;
        lp_res_t r = lp_match(&ms, src, it->pat.ptr);
        if (r.err != PROVEN_OK) {
            it->done = true;
            return r.err;
        }
        if (r.res != NULL) {
            proven_size_t m_start = (proven_size_t)(src - ms.src_init);
            proven_size_t m_end = (proven_size_t)(r.res - ms.src_init);
            if (!it->has_last_match || m_end != it->last_match || m_end != m_start) {
                it->pos = m_end;
                it->last_match = m_end;
                it->has_last_match = true;
                *found = true;
                if (start) *start = m_start;
                if (end) *end = m_end;
                lp_fill_caps(&ms, caps, ncaps);
                return PROVEN_OK;
            }
            /* Skip empty match ending at previous match end and advance one byte. */
        }
        if (src == ms.src_end) break;
    }

    it->done = true;
    return PROVEN_OK;
}

static proven_err_t lp_validate_repl(proven_u8str_view_t repl, proven_size_t pat_ncaps) {
    if (repl.size > 0 && !repl.ptr) return PROVEN_ERR_INVALID_ARG;
    for (proven_size_t i = 0; i < repl.size; ++i) {
        if (repl.ptr[i] != '%') continue;
        if (i + 1 >= repl.size) return PROVEN_ERR_INVALID_FORMAT;
        proven_byte_t next = repl.ptr[++i];
        if (next == '%') continue;
        if (!lp_is_digit(next)) return PROVEN_ERR_INVALID_FORMAT;
        proven_size_t idx = (proven_size_t)(next - '0');
        if (idx > 1u && idx > pat_ncaps) return PROVEN_ERR_INVALID_FORMAT;
        /* idx == 1 with pat_ncaps == 0 is valid in Lua (refers to whole match). */
    }
    return PROVEN_OK;
}

static proven_err_t lp_append_decimal(proven_allocator_t alloc, proven_u8str_t *out, proven_size_t v) {
    char buf[32];
    proven_size_t n = 0;
    do {
        buf[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v > 0);
    for (proven_size_t i = n; i > 0; --i) {
        proven_err_t err = proven_u8str_append_byte(alloc, out, (proven_byte_t)buf[i - 1]);
        if (err != PROVEN_OK) return err;
    }
    return PROVEN_OK;
}

typedef struct {
    proven_u8str_view_t s;
    proven_u8str_view_t repl;
} lp_str_repl_ctx_t;

static proven_err_t lp_str_repl_cb(
    void *ctx_ptr,
    proven_u8str_view_t whole,
    const proven_luapat_cap_t *caps,
    proven_size_t ncaps,
    proven_allocator_t alloc,
    proven_u8str_t *out,
    bool *keep_original) {
    *keep_original = false;
    const lp_str_repl_ctx_t *ctx = (const lp_str_repl_ctx_t *)ctx_ptr;
    proven_u8str_view_t repl = ctx->repl;
    proven_size_t chunk_start = 0;

    for (proven_size_t i = 0; i < repl.size; ++i) {
        if (repl.ptr[i] != '%') continue;
        if (i > chunk_start) {
            proven_err_t err = proven_u8str_append_grow(
                alloc, out, (proven_u8str_view_t){ repl.ptr + chunk_start, i - chunk_start });
            if (err != PROVEN_OK) return err;
        }
        proven_byte_t next = repl.ptr[++i];
        if (next == '%') {
            proven_err_t err = proven_u8str_append_byte(alloc, out, '%');
            if (err != PROVEN_OK) return err;
        } else {
            proven_size_t idx = (proven_size_t)(next - '0');
            if (idx == 0u || (ncaps == 0u && idx == 1u)) {
                proven_err_t err = proven_u8str_append_grow(alloc, out, whole);
                if (err != PROVEN_OK) return err;
            } else {
                if (idx - 1u >= ncaps) return PROVEN_ERR_INVALID_FORMAT;
                const proven_luapat_cap_t *c = &caps[idx - 1u];
                if (c->position) {
                    proven_err_t err = lp_append_decimal(alloc, out, c->start);
                    if (err != PROVEN_OK) return err;
                } else {
                    proven_u8str_view_t cv = { ctx->s.ptr + c->start, c->len };
                    proven_err_t err = proven_u8str_append_grow(alloc, out, cv);
                    if (err != PROVEN_OK) return err;
                }
            }
        }
        chunk_start = i + 1u;
    }
    if (repl.size > chunk_start) {
        return proven_u8str_append_grow(
            alloc, out, (proven_u8str_view_t){ repl.ptr + chunk_start, repl.size - chunk_start });
    }
    return PROVEN_OK;
}

static proven_err_t lp_gsub_impl(
    proven_allocator_t alloc,
    proven_u8str_view_t s,
    proven_u8str_view_t pat,
    proven_luapat_replace_fn cb,
    void *ctx,
    proven_size_t max_repl,
    proven_u64 max_steps,
    proven_u8str_t *out,
    proven_size_t *count,
    const lp_str_repl_ctx_t *opt_str_repl) {
    if (!proven_alloc_is_valid(alloc) || !cb || !out || !proven_u8str_is_valid(out) ||
        (s.size > 0 && !s.ptr) || (pat.size > 0 && !pat.ptr)) {
        if (count) *count = 0;
        return PROVEN_ERR_INVALID_ARG;
    }

    s = lp_view(s);
    pat = lp_view(pat);

    proven_size_t pat_ncaps = 0;
    proven_err_t err = lp_validate_impl(pat, &pat_ncaps);
    if (err != PROVEN_OK) {
        if (count) *count = 0;
        return err;
    }
    if (opt_str_repl) {
        err = lp_validate_repl(opt_str_repl->repl, pat_ncaps);
        if (err != PROVEN_OK) {
            if (count) *count = 0;
            return err;
        }
    }

    proven_size_t saved_len = out->internal.len;
    bool anchor = pat.size > 0 && pat.ptr[0] == '^';
    const proven_byte_t *p = pat.ptr + (anchor ? 1u : 0u);
    const proven_byte_t *p_end = pat.ptr + pat.size;

    lp_state_t ms = {
        .src_init = s.ptr,
        .src_end = s.ptr + s.size,
        .p_end = p_end,
        .steps = 0,
        .max_steps = lp_effective_steps(s.size, max_steps),
        .depth = 0,
        .level = 0,
    };

    proven_size_t n = 0;
    const proven_byte_t *src = s.ptr;
    const proven_byte_t *last_match = NULL;

    while (n < max_repl) {
        ms.level = 0;
        lp_res_t r = lp_match(&ms, src, p);
        if (r.err != PROVEN_OK) {
            out->internal.len = saved_len;
            if (count) *count = 0;
            return r.err;
        }
        if (r.res != NULL && r.res != last_match) {
            ++n;
            proven_luapat_cap_t caps[PROVEN_LUAPAT_CAPTURES_MAX];
            proven_size_t ncaps = 0;
            lp_fill_caps(&ms, caps, &ncaps);
            proven_u8str_view_t whole = { src, (proven_size_t)(r.res - src) };
            bool keep = false;
            err = cb(ctx, whole, caps, ncaps, alloc, out, &keep);
            if (err != PROVEN_OK) {
                out->internal.len = saved_len;
                if (count) *count = 0;
                return err;
            }
            if (keep) {
                err = proven_u8str_append_grow(alloc, out, whole);
                if (err != PROVEN_OK) {
                    out->internal.len = saved_len;
                    if (count) *count = 0;
                    return err;
                }
            }
            src = last_match = r.res;
        } else if (src < ms.src_end) {
            err = proven_u8str_append_byte(alloc, out, *src++);
            if (err != PROVEN_OK) {
                out->internal.len = saved_len;
                if (count) *count = 0;
                return err;
            }
        } else {
            break;
        }
        if (anchor) break;
    }

    if (src < ms.src_end) {
        err = proven_u8str_append_grow(
            alloc, out, (proven_u8str_view_t){ src, (proven_size_t)(ms.src_end - src) });
        if (err != PROVEN_OK) {
            out->internal.len = saved_len;
            if (count) *count = 0;
            return err;
        }
    }

    if (count) *count = n;
    return PROVEN_OK;
}

proven_err_t proven_luapat_gsub(
    proven_allocator_t alloc,
    proven_u8str_view_t s,
    proven_u8str_view_t pat,
    proven_u8str_view_t repl,
    proven_size_t max_repl,
    proven_u64 max_steps,
    proven_u8str_t *out,
    proven_size_t *count) {
    if (repl.size > 0 && !repl.ptr) {
        if (count) *count = 0;
        return PROVEN_ERR_INVALID_ARG;
    }
    lp_str_repl_ctx_t ctx = { .s = lp_view(s), .repl = lp_view(repl) };
    return lp_gsub_impl(alloc, s, pat, lp_str_repl_cb, &ctx, max_repl, max_steps, out, count, &ctx);
}

proven_err_t proven_luapat_gsub_fn(
    proven_allocator_t alloc,
    proven_u8str_view_t s,
    proven_u8str_view_t pat,
    proven_luapat_replace_fn cb,
    void *ctx,
    proven_size_t max_repl,
    proven_u64 max_steps,
    proven_u8str_t *out,
    proven_size_t *count) {
    return lp_gsub_impl(alloc, s, pat, cb, ctx, max_repl, max_steps, out, count, NULL);
}
