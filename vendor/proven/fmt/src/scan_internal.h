/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_SCAN_INTERNAL_H
#define PROVEN_SCAN_INTERNAL_H

#include "proven/scan.h"

#include <limits.h>

static inline bool is_whitespace(proven_u8 c) {
    return c == (proven_u8)' ' || c == (proven_u8)'\n' || c == (proven_u8)'\r' ||
           c == (proven_u8)'\t' || c == (proven_u8)'\v' || c == (proven_u8)'\f';
}

static inline bool is_digit(proven_u8 c) {
    return c >= (proven_u8)'0' && c <= (proven_u8)'9';
}

/* The parse failed at the very end of what we have: over a stream, that means "ask again
 * when more has arrived", not "this input is wrong". */
static inline void scan_mark_needs_more(proven_scan_t *scan) {
    if (scan) scan->needs_more = true;
}

static inline bool scan_valid(const proven_scan_t *scan) {
    return scan && (scan->view.size == 0 || scan->view.ptr != (void*)0) && scan->cursor <= scan->view.size;
}


#endif /* PROVEN_SCAN_INTERNAL_H */
