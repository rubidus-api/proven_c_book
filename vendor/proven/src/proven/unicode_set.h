/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_UNICODE_SET_H
#define PROVEN_UNICODE_SET_H

/* Reading unicode_tables.h's sets. After the tables. */

static inline bool uni_in(const uni_set_t *t, proven_u32 cp) {
    if (cp >= t->limit) return false;
    const proven_size_t at = ((proven_size_t)t->top[cp >> (t->s + t->m)] << t->m) + ((cp >> t->s) & ((1u << t->m) - 1));
    const proven_size_t block = t->mid8 ? t->mid8[at] : t->mid16[at];
    const proven_u32 bit = cp & ((1u << t->s) - 1);
    return (t->bits[(block << (t->s - 3)) + (bit >> 3)] >> (bit & 7)) & 1;
}

/* `n` numbers: the first and last of each range, ascending. */
[[maybe_unused]] static bool uni_in_ranges(const proven_u32 *r, proven_size_t n, proven_u32 cp) {
    proven_size_t lo = 0, hi = n / 2;
    while (lo < hi) {
        const proven_size_t mid = lo + (hi - lo) / 2;
        if (cp < r[2 * mid]) hi = mid;
        else if (cp > r[2 * mid + 1]) lo = mid + 1;
        else return true;
    }
    return false;
}

#endif
