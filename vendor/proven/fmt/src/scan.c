/* SPDX-License-Identifier: MIT */
#include "scan_internal.h"
void proven_scan_skip_whitespace(proven_scan_t *scan) {
    if (!scan_valid(scan)) return;
    while (scan->cursor < scan->view.size && is_whitespace(scan->view.ptr[scan->cursor])) {
        scan->cursor++;
    }
}

proven_result_u64_t proven_scan_u64(proven_scan_t *scan) {
    if (!scan_valid(scan)) return (proven_result_u64_t){ .err = PROVEN_ERR_INVALID_ARG };
    scan->needs_more = false;
    proven_scan_skip_whitespace(scan);

    proven_size_t start_cursor = scan->cursor;
    if (scan->cursor >= scan->view.size) {
        scan_mark_needs_more(scan);
        return (proven_result_u64_t){ .err = PROVEN_ERR_INVALID_ARG };
    }
    if (!is_digit(scan->view.ptr[scan->cursor])) {
        return (proven_result_u64_t){ .err = PROVEN_ERR_INVALID_ARG };
    }

    proven_u64 val = 0;
    while (scan->cursor < scan->view.size && is_digit(scan->view.ptr[scan->cursor])) {
        proven_u64 digit = (proven_u64)(scan->view.ptr[scan->cursor] - (proven_u8)'0');
        // Pre-multiplication overflow check
        if (val > (0xFFFFFFFFFFFFFFFFull / 10)) {
            scan->cursor = start_cursor;
            return (proven_result_u64_t){ .err = PROVEN_ERR_OVERFLOW };
        }
        val *= 10;
        // Post-addition overflow check
        if (val > (0xFFFFFFFFFFFFFFFFull - digit)) {
            scan->cursor = start_cursor;
            return (proven_result_u64_t){ .err = PROVEN_ERR_OVERFLOW };
        }
        val += digit;
        scan->cursor++;
    }

    return (proven_result_u64_t){ .val = val, .err = PROVEN_OK };
}

proven_result_i64_t proven_scan_i64(proven_scan_t *scan) {
    if (!scan_valid(scan)) return (proven_result_i64_t){ .err = PROVEN_ERR_INVALID_ARG };
    scan->needs_more = false;
    proven_scan_skip_whitespace(scan);

    proven_size_t start_cursor = scan->cursor;
    if (scan->cursor >= scan->view.size) {
        scan_mark_needs_more(scan);
        return (proven_result_i64_t){ .err = PROVEN_ERR_INVALID_ARG };
    }

    bool negative = false;
    if (scan->view.ptr[scan->cursor] == (proven_u8)'-') {
        negative = true;
        scan->cursor++;
    } else if (scan->view.ptr[scan->cursor] == (proven_u8)'+') {
        scan->cursor++;
    }

    // No whitespace allowed after sign
    if (scan->cursor >= scan->view.size) {
        /* A sign and nothing after it. Over a stream the digits are simply still in
         * flight - "-" arrived, "12" has not - and calling that a malformed number
         * meant the buffered scanner could not read a number split across a read. */
        scan_mark_needs_more(scan);
        scan->cursor = start_cursor;
        return (proven_result_i64_t){ .err = PROVEN_ERR_INVALID_ARG };
    }
    if (!is_digit(scan->view.ptr[scan->cursor])) {
        scan->cursor = start_cursor;
        return (proven_result_i64_t){ .err = PROVEN_ERR_INVALID_ARG };
    }

    // We don't call proven_scan_u64 here because it skips whitespace.
    // Instead we do a manual unsigned parse.
    proven_u64 uval = 0;
    while (scan->cursor < scan->view.size && is_digit(scan->view.ptr[scan->cursor])) {
        proven_u64 digit = (proven_u64)(scan->view.ptr[scan->cursor] - (proven_u8)'0');
        if (uval > (0xFFFFFFFFFFFFFFFFull / 10)) {
            scan->cursor = start_cursor;
            return (proven_result_i64_t){ .err = PROVEN_ERR_OVERFLOW };
        }
        uval *= 10;
        if (uval > (0xFFFFFFFFFFFFFFFFull - digit)) {
            scan->cursor = start_cursor;
            return (proven_result_i64_t){ .err = PROVEN_ERR_OVERFLOW };
        }
        uval += digit;
        scan->cursor++;
    }

    if (negative) {
        if (uval > 0x8000000000000000ull) {
            scan->cursor = start_cursor;
            return (proven_result_i64_t){ .err = PROVEN_ERR_OVERFLOW };
        }
        proven_i64 final_val;
        if (uval == 0x8000000000000000ull) {
            final_val = (proven_i64)(-9223372036854775807ll - 1ll);
        } else {
            final_val = -(proven_i64)uval;
        }
        return (proven_result_i64_t){ .val = final_val, .err = PROVEN_OK };
    } else {
        if (uval > 0x7FFFFFFFFFFFFFFFull) {
            scan->cursor = start_cursor;
            return (proven_result_i64_t){ .err = PROVEN_ERR_OVERFLOW };
        }
        return (proven_result_i64_t){ .val = (proven_i64)uval, .err = PROVEN_OK };
    }
}

static int hex_value(proven_u8 c) {
    if (c >= (proven_u8)'0' && c <= (proven_u8)'9') return c - (proven_u8)'0';
    if (c >= (proven_u8)'a' && c <= (proven_u8)'f') return c - (proven_u8)'a' + 10;
    if (c >= (proven_u8)'A' && c <= (proven_u8)'F') return c - (proven_u8)'A' + 10;
    return -1;
}

/*
 * Hexadecimal digits at the cursor, with an optional "0x" / "0X" before them - the prefix is
 * taken only when a hex digit follows it, as strtoul takes it, so "0xg" is the number 0 followed
 * by "xg". On failure the cursor goes back to `start`.
 */
static proven_result_u64_t scan_hex_magnitude(proven_scan_t *scan, proven_size_t start) {
    const proven_u8 *p = scan->view.ptr;
    proven_size_t n = scan->view.size;
    if (scan->cursor >= n) {
        scan_mark_needs_more(scan);
        scan->cursor = start;
        return (proven_result_u64_t){ .err = PROVEN_ERR_INVALID_ARG };
    }
    if (p[scan->cursor] == (proven_u8)'0' && scan->cursor + 1 < n &&
        (p[scan->cursor + 1] == (proven_u8)'x' || p[scan->cursor + 1] == (proven_u8)'X')) {
        if (scan->cursor + 2 < n && hex_value(p[scan->cursor + 2]) >= 0) {
            scan->cursor += 2;
        } else if (scan->cursor + 2 == n) {
            /* "0x" at the end of what has arrived: over a stream the digits may be next.
             * Parse the 0 as a complete view would, and ask for more. */
            scan_mark_needs_more(scan);
        }
    }
    if (hex_value(p[scan->cursor]) < 0) {
        scan->cursor = start;
        return (proven_result_u64_t){ .err = PROVEN_ERR_INVALID_ARG };
    }
    proven_u64 val = 0;
    while (scan->cursor < n) {
        int d = hex_value(p[scan->cursor]);
        if (d < 0) break;
        if (val > (0xFFFFFFFFFFFFFFFFull >> 4)) {
            scan->cursor = start;
            return (proven_result_u64_t){ .err = PROVEN_ERR_OVERFLOW };
        }
        val = (val << 4) | (proven_u64)d;
        scan->cursor++;
    }
    return (proven_result_u64_t){ .val = val, .err = PROVEN_OK };
}

proven_result_u64_t proven_scan_u64_hex(proven_scan_t *scan) {
    if (!scan_valid(scan)) return (proven_result_u64_t){ .err = PROVEN_ERR_INVALID_ARG };
    scan->needs_more = false;
    proven_scan_skip_whitespace(scan);
    return scan_hex_magnitude(scan, scan->cursor);
}

proven_result_i64_t proven_scan_i64_hex(proven_scan_t *scan) {
    if (!scan_valid(scan)) return (proven_result_i64_t){ .err = PROVEN_ERR_INVALID_ARG };
    scan->needs_more = false;
    proven_scan_skip_whitespace(scan);

    proven_size_t start = scan->cursor;
    bool negative = false;
    if (scan->cursor < scan->view.size &&
        (scan->view.ptr[scan->cursor] == (proven_u8)'-' || scan->view.ptr[scan->cursor] == (proven_u8)'+')) {
        negative = scan->view.ptr[scan->cursor] == (proven_u8)'-';
        scan->cursor++;
    }
    proven_result_u64_t m = scan_hex_magnitude(scan, start);
    if (!proven_is_ok(m.err)) return (proven_result_i64_t){ .err = m.err };
    if (negative) {
        if (m.val > 0x8000000000000000ull) {
            scan->cursor = start;
            return (proven_result_i64_t){ .err = PROVEN_ERR_OVERFLOW };
        }
        proven_i64 v = (m.val == 0x8000000000000000ull) ? (proven_i64)(-9223372036854775807ll - 1ll) : -(proven_i64)m.val;
        return (proven_result_i64_t){ .val = v, .err = PROVEN_OK };
    }
    if (m.val > 0x7FFFFFFFFFFFFFFFull) {
        scan->cursor = start;
        return (proven_result_i64_t){ .err = PROVEN_ERR_OVERFLOW };
    }
    return (proven_result_i64_t){ .val = (proven_i64)m.val, .err = PROVEN_OK };
}

proven_result_u8str_view_t proven_scan_str(proven_scan_t *scan) {
    if (!scan_valid(scan)) return (proven_result_u8str_view_t){ .err = PROVEN_ERR_INVALID_ARG };
    scan->needs_more = false;
    proven_scan_skip_whitespace(scan);

    if (scan->cursor >= scan->view.size) {
        scan_mark_needs_more(scan);
        return (proven_result_u8str_view_t){ .err = PROVEN_ERR_INVALID_ARG };
    }

    proven_size_t start = scan->cursor;
    while (scan->cursor < scan->view.size && !is_whitespace(scan->view.ptr[scan->cursor])) {
        scan->cursor++;
    }

    proven_u8str_view_t token = {
        .ptr = scan->view.ptr + start,
        .size = scan->cursor - start
    };

    return (proven_result_u8str_view_t){ .val = token, .err = PROVEN_OK };
}

proven_err_t proven_scan_skip_until(proven_scan_t *scan, proven_u8str_view_t target) {
    if (!scan_valid(scan)) return PROVEN_ERR_INVALID_ARG;
    if (target.size > 0 && !target.ptr) return PROVEN_ERR_INVALID_ARG;
    if (target.size == 0) return PROVEN_OK;

    if (target.size > scan->view.size - scan->cursor) {
        return PROVEN_ERR_NOT_FOUND;
    }

    proven_size_t last = scan->view.size - target.size;
    for (proven_size_t i = scan->cursor; i <= last; ++i) {
        bool match = true;
        for (proven_size_t j = 0; j < target.size; ++j) {
            if (scan->view.ptr[i + j] != target.ptr[j]) {
                match = false;
                break;
            }
        }
        if (match) {
            scan->cursor = i;
            return PROVEN_OK;
        }
    }

    return PROVEN_ERR_NOT_FOUND;
}

void proven_scan_skip_until_number(proven_scan_t *scan) {
    if (!scan_valid(scan)) return;
    while (scan->cursor < scan->view.size) {
        proven_u8 c = scan->view.ptr[scan->cursor];

        if (is_digit(c)) {
            break;
        }

        // Check for minus/plus sign directly followed by a digit
        if ((c == (proven_u8)'-' || c == (proven_u8)'+') && scan->cursor + 1 < scan->view.size) {
            if (is_digit(scan->view.ptr[scan->cursor + 1])) {
                break;
            }
        }

        scan->cursor++;
    }
}
