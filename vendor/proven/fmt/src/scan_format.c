/* SPDX-License-Identifier: MIT */
#include "scan_internal.h"
/* The placeholder at p (which is '{'): "{}"; for an integer "{:x}" / "{:X}" - read it as
 * hexadecimal (*letter 'x'); for a double scanf's letters "{:f}", "{:e}", "{:E}", "{:g}",
 * "{:G}" - read it as "{}" does, any form the formatter writes (*letter 'g'). Returns its
 * length, or 0 when it is none of these. */
static int placeholder_len(const char *p, char *letter) {
    *letter = 0;
    if (p[1] == '}') return 2;
    if (p[1] == ':' && p[2] != '\0' && p[3] == '}') {
        switch (p[2]) {
            case 'x': case 'X': *letter = 'x'; return 4;
            case 'f': case 'e': case 'E': case 'g': case 'G': *letter = 'g'; return 4;
            default: break;
        }
    }
    return 0;
}

static proven_result_i64_t scan_i64_as(proven_scan_t *scan, bool hex) {
    return hex ? proven_scan_i64_hex(scan) : proven_scan_i64(scan);
}

static proven_result_u64_t scan_u64_as(proven_scan_t *scan, bool hex) {
    return hex ? proven_scan_u64_hex(scan) : proven_scan_u64(scan);
}

/* One integer within [lo, hi] into *out. On any failure the cursor is where it was. `dest` is only
 * looked at for NULL. */
static proven_err_t scan_signed(proven_scan_t *scan, bool hex, const void *dest, proven_i64 lo, proven_i64 hi, proven_i64 *out) {
    if (!dest) return PROVEN_ERR_INVALID_ARG;
    const proven_size_t start = scan->cursor;
    const proven_result_i64_t r = scan_i64_as(scan, hex);
    const proven_err_t e = r.err != PROVEN_OK ? r.err : r.val < lo || r.val > hi ? PROVEN_ERR_OVERFLOW : PROVEN_OK;
    if (e != PROVEN_OK) scan->cursor = start;
    else *out = r.val;
    return e;
}

static proven_err_t scan_unsigned(proven_scan_t *scan, bool hex, const void *dest, proven_u64 hi, proven_u64 *out) {
    if (!dest) return PROVEN_ERR_INVALID_ARG;
    const proven_size_t start = scan->cursor;
    const proven_result_u64_t r = scan_u64_as(scan, hex);
    const proven_err_t e = r.err != PROVEN_OK ? r.err : r.val > hi ? PROVEN_ERR_OVERFLOW : PROVEN_OK;
    if (e != PROVEN_OK) scan->cursor = start;
    else *out = r.val;
    return e;
}

static proven_err_t proven_scan_fmt_count_placeholders(const char *fmt, proven_size_t *out_count) {
    proven_size_t count = 0;

    for (const char *p = fmt; *p; ++p) {
        if (*p == '{') {
            char letter;
            int len = placeholder_len(p, &letter);
            if (len == 0) {
                return PROVEN_ERR_INVALID_ARG;
            }
            if (count == PROVEN_SIZE_MAX) {
                return PROVEN_ERR_OVERFLOW;
            }
            count++;
            p += len - 1;
        }
    }

    *out_count = count;
    return PROVEN_OK;
}

proven_err_t proven_scan_fmt_v2_internal(proven_scan_t *scan, const char *fmt, const proven_scan_arg_t *args, proven_size_t args_count) {
    if (!scan_valid(scan) || !fmt || (args_count > 0 && !args)) return PROVEN_ERR_INVALID_ARG;
    if (args_count == 0 || args[0].type != PROVEN_SCAN_ARG_TYPE_NONE) return PROVEN_ERR_INVALID_ARG;
    scan->needs_more = false;

    proven_size_t placeholder_count = 0;
    proven_err_t count_err = proven_scan_fmt_count_placeholders(fmt, &placeholder_count);

    if (count_err != PROVEN_OK) {
        return count_err;
    }

    // args_count is always at least 1 (the sentinel)
    if (placeholder_count != args_count - 1) {
        return PROVEN_ERR_INVALID_ARG;
    }

    proven_size_t arg_idx = 1; // start from 1 since index 0 is proven_scan_arg_none()
    const char *p = fmt;

    while (*p != '\0') {
        if (*p == '{') {
            char letter = 0;
            int ph_len = placeholder_len(p, &letter);
            if (ph_len > 0) {
                p += ph_len;
                const bool hex = letter == 'x';

                if (arg_idx >= args_count) return PROVEN_ERR_INVALID_ARG;

                const proven_scan_arg_t *arg = &args[arg_idx++];
                /* A float letter names a double. */
                if (letter == 'g' && arg->type != PROVEN_SCAN_ARG_TYPE_F64) return PROVEN_ERR_INVALID_FORMAT;

                proven_err_t err;
                proven_i64 sv = 0;
                proven_u64 uv = 0;
                switch (arg->type) {
                    case PROVEN_SCAN_ARG_TYPE_I32:
                        err = scan_signed(scan, hex, arg->ptr.i32, INT32_MIN, INT32_MAX, &sv);
                        if (err != PROVEN_OK) return err;
                        *arg->ptr.i32 = (proven_i32)sv;
                        break;
                    case PROVEN_SCAN_ARG_TYPE_U32:
                        err = scan_unsigned(scan, hex, arg->ptr.u32, UINT32_MAX, &uv);
                        if (err != PROVEN_OK) return err;
                        *arg->ptr.u32 = (proven_u32)uv;
                        break;
                    case PROVEN_SCAN_ARG_TYPE_I64:
                        err = scan_signed(scan, hex, arg->ptr.i64, INT64_MIN, INT64_MAX, &sv);
                        if (err != PROVEN_OK) return err;
                        *arg->ptr.i64 = (proven_i64)sv;
                        break;
                    case PROVEN_SCAN_ARG_TYPE_U64:
                        err = scan_unsigned(scan, hex, arg->ptr.u64, UINT64_MAX, &uv);
                        if (err != PROVEN_OK) return err;
                        *arg->ptr.u64 = (proven_u64)uv;
                        break;
                    case PROVEN_SCAN_ARG_TYPE_SHORT:
                        err = scan_signed(scan, hex, arg->ptr.s, SHRT_MIN, SHRT_MAX, &sv);
                        if (err != PROVEN_OK) return err;
                        *arg->ptr.s = (short)sv;
                        break;
                    case PROVEN_SCAN_ARG_TYPE_USHORT:
                        err = scan_unsigned(scan, hex, arg->ptr.us, USHRT_MAX, &uv);
                        if (err != PROVEN_OK) return err;
                        *arg->ptr.us = (unsigned short)uv;
                        break;
                    case PROVEN_SCAN_ARG_TYPE_INT:
                        err = scan_signed(scan, hex, arg->ptr.i, INT_MIN, INT_MAX, &sv);
                        if (err != PROVEN_OK) return err;
                        *arg->ptr.i = (int)sv;
                        break;
                    case PROVEN_SCAN_ARG_TYPE_UINT:
                        err = scan_unsigned(scan, hex, arg->ptr.ui, UINT_MAX, &uv);
                        if (err != PROVEN_OK) return err;
                        *arg->ptr.ui = (unsigned int)uv;
                        break;
                    case PROVEN_SCAN_ARG_TYPE_LONG:
                        err = scan_signed(scan, hex, arg->ptr.l, LONG_MIN, LONG_MAX, &sv);
                        if (err != PROVEN_OK) return err;
                        *arg->ptr.l = (long)sv;
                        break;
                    case PROVEN_SCAN_ARG_TYPE_ULONG:
                        err = scan_unsigned(scan, hex, arg->ptr.ul, ULONG_MAX, &uv);
                        if (err != PROVEN_OK) return err;
                        *arg->ptr.ul = (unsigned long)uv;
                        break;
                    case PROVEN_SCAN_ARG_TYPE_LLONG:
                        err = scan_signed(scan, hex, arg->ptr.ll, LLONG_MIN, LLONG_MAX, &sv);
                        if (err != PROVEN_OK) return err;
                        *arg->ptr.ll = (long long)sv;
                        break;
                    case PROVEN_SCAN_ARG_TYPE_ULLONG:
                        err = scan_unsigned(scan, hex, arg->ptr.ull, ULLONG_MAX, &uv);
                        if (err != PROVEN_OK) return err;
                        *arg->ptr.ull = (unsigned long long)uv;
                        break;
                    case PROVEN_SCAN_ARG_TYPE_F64: {
                        proven_size_t arg_start = scan->cursor;
                        if (!arg->ptr.f64.dest || !arg->ptr.f64.parse) {
                            scan->cursor = arg_start;
                            return PROVEN_ERR_INVALID_ARG;
                        }
                        if (hex) return PROVEN_ERR_INVALID_FORMAT;   /* {:x} names an integer */
                        proven_result_f64_t res = arg->ptr.f64.parse(scan);
                        if (res.err != PROVEN_OK) {
                            scan->cursor = arg_start;
                            return res.err;
                        }
                        *arg->ptr.f64.dest = res.val;
                        break;
                    }
                    case PROVEN_SCAN_ARG_TYPE_STR_VIEW: {
                        proven_size_t arg_start = scan->cursor;
                        if (!arg->ptr.str_view) {
                            scan->cursor = arg_start;
                            return PROVEN_ERR_INVALID_ARG;
                        }
                        if (hex) return PROVEN_ERR_INVALID_FORMAT;
                        proven_result_u8str_view_t res = proven_scan_str(scan);
                        if (res.err != PROVEN_OK) {
                            scan->cursor = arg_start;
                            return res.err;
                        }
                        *arg->ptr.str_view = res.val;
                        break;
                    }
                    default:
                        return PROVEN_ERR_INVALID_ARG;
                }
            } else {
                /* "{}", "{:x}" and the float letters only; anything else was refused by the count above. */
                return PROVEN_ERR_INVALID_ARG;
            }
        } else {
            // Literal character match
            // skip whitespaces in scanner if format specifies a space
            if (is_whitespace((proven_u8)*p)) {
                proven_scan_skip_whitespace(scan);
                while (*p != '\0' && is_whitespace((proven_u8)*p)) p++;
                continue;
            } else {
                if (scan->cursor >= scan->view.size) {
                    /* The literal is not absent - it has not arrived. "key=" against a
                     * pipe that has so far delivered "ke" is not a mismatch. */
                    scan_mark_needs_more(scan);
                    return PROVEN_ERR_NOT_FOUND;
                }
                if (scan->view.ptr[scan->cursor] != (proven_u8)*p) {
                    return PROVEN_ERR_NOT_FOUND;
                }
                scan->cursor++;
                p++;
            }
        }
    }

    return PROVEN_OK;
}
