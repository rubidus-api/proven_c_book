/* SPDX-License-Identifier: MIT */
#include "proven/unicode.h"
#define UNI_SIMPLE
#include "unicode_tables.h"

static proven_u32 uni_map(const uni_run_t *runs, proven_size_t n, proven_u32 cp) {
    proven_size_t lo = 0, hi = n;                          /* the last run that begins at or before cp */
    while (lo < hi) {
        const proven_size_t mid = lo + (hi - lo) / 2;
        if ((runs[mid].first & 0x7fffffffu) <= cp) lo = mid + 1; else hi = mid;
    }
    if (lo == 0) return cp;
    const uni_run_t r = runs[lo - 1];
    const proven_u32 off = cp - (r.first & 0x7fffffffu), step = r.first >> 31;
    const proven_u32 count = (proven_u32)r.packed & 2047u;
    if ((off & step) != 0 || (off >> step) >= count) return cp;
    return (proven_u32)((proven_i32)cp + (r.packed - (proven_i32)count) / 2048);
}
#define MAP(t, cp) uni_map(t, sizeof t / sizeof t[0], cp)

proven_u32 proven_cp_to_lower(proven_u32 cp) { return cp < 0x80 ? cp + (cp - 'A' < 26u ? 32u : 0u) : MAP(uni_lower, cp); }
proven_u32 proven_cp_to_upper(proven_u32 cp) { return cp < 0x80 ? cp - (cp - 'a' < 26u ? 32u : 0u) : MAP(uni_upper, cp); }
proven_u32 proven_cp_to_title(proven_u32 cp) { return cp < 0x80 ? cp - (cp - 'a' < 26u ? 32u : 0u) : MAP(uni_title, cp); }
proven_u32 proven_cp_fold(proven_u32 cp) { return cp < 0x80 ? cp + (cp - 'A' < 26u ? 32u : 0u) : MAP(uni_fold, cp); }
