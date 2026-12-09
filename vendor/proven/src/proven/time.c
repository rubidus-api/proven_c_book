/* SPDX-License-Identifier: MIT */
#include "proven/time.h"
#include "proven/utf.h"
#include "proven/u8str.h"
#include "proven/fmt.h"
#include "proven/memory.h"
#include "../../platform/proven_sys_time.h"

static const proven_u8str_view_t time_month_names[12] = {
    PROVEN_LIT_INIT("January"), PROVEN_LIT_INIT("February"), PROVEN_LIT_INIT("March"), PROVEN_LIT_INIT("April"), PROVEN_LIT_INIT("May"), PROVEN_LIT_INIT("June"),
    PROVEN_LIT_INIT("July"), PROVEN_LIT_INIT("August"), PROVEN_LIT_INIT("September"), PROVEN_LIT_INIT("October"), PROVEN_LIT_INIT("November"), PROVEN_LIT_INIT("December")
};

static const proven_u8str_view_t time_month_short_names[12] = {
    PROVEN_LIT_INIT("Jan"), PROVEN_LIT_INIT("Feb"), PROVEN_LIT_INIT("Mar"), PROVEN_LIT_INIT("Apr"), PROVEN_LIT_INIT("May"), PROVEN_LIT_INIT("Jun"),
    PROVEN_LIT_INIT("Jul"), PROVEN_LIT_INIT("Aug"), PROVEN_LIT_INIT("Sep"), PROVEN_LIT_INIT("Oct"), PROVEN_LIT_INIT("Nov"), PROVEN_LIT_INIT("Dec")
};

static const proven_u8str_view_t time_weekday_names[7] = {
    PROVEN_LIT_INIT("Sunday"), PROVEN_LIT_INIT("Monday"), PROVEN_LIT_INIT("Tuesday"), PROVEN_LIT_INIT("Wednesday"), PROVEN_LIT_INIT("Thursday"), PROVEN_LIT_INIT("Friday"), PROVEN_LIT_INIT("Saturday")
};

static const proven_u8str_view_t time_weekday_short_names[7] = {
    PROVEN_LIT_INIT("Sun"), PROVEN_LIT_INIT("Mon"), PROVEN_LIT_INIT("Tue"), PROVEN_LIT_INIT("Wed"), PROVEN_LIT_INIT("Thu"), PROVEN_LIT_INIT("Fri"), PROVEN_LIT_INIT("Sat")
};

const proven_time_locale_t proven_time_locale_en = {
    .month_names = time_month_names,
    .month_short_names = time_month_short_names,
    .weekday_names = time_weekday_names,
    .weekday_short_names = time_weekday_short_names
};

proven_err_t proven_time_u8_fmt(proven_allocator_t alloc, proven_u8str_t *str, proven_datetime_t dt, const proven_time_locale_t *locale, const char *fmt) {
    if (!str || !fmt) return PROVEN_ERR_INVALID_ARG;
    if (!locale) locale = &proven_time_locale_en;
    
    const char *p = fmt;
    while (*p) {
        if (*p == '{') {
            p++;
            if (*p == '{') {
                proven_err_t err = proven_u8str_append_byte(alloc, str, '{');
                if (!PROVEN_IS_OK(err)) return err;
                p++;
                continue;
            }
            
            const char *key_start = p;
            while (*p && *p != ':' && *p != '}') p++;
            const char *key_end = p;
            
            const char *spec_start = NULL;
            const char *spec_end = NULL;
            if (*p == ':') {
                spec_start = p;
                while (*p && *p != '}') p++;
                spec_end = p;
            } else {
                spec_start = p;
                spec_end = p;
            }
            
            if (*p == '}') p++;
            
            char fmt_buf[64];
            int fmt_len = 0;
            fmt_buf[fmt_len++] = '{';
            if (spec_start && spec_end > spec_start) {
                for (const char *s = spec_start; s < spec_end && fmt_len < 60; s++) {
                    fmt_buf[fmt_len++] = *s;
                }
            }
            fmt_buf[fmt_len++] = '}';
            fmt_buf[fmt_len] = '\0';
            
            proven_size_t key_len = (proven_size_t)(key_end - key_start);
            #define KEY_EQ(str_lit) (key_len == (sizeof(str_lit)-1) && proven_memcmp(key_start, str_lit, key_len) == 0)
            
            proven_err_t err = PROVEN_OK;
            if (KEY_EQ("year")) {
                err = proven_u8str_append_fmt_grow(alloc, str, fmt_buf, PROVEN_ARG(dt.year)).err;
            } else if (KEY_EQ("month")) {
                err = proven_u8str_append_fmt_grow(alloc, str, fmt_buf, PROVEN_ARG(dt.month)).err;
            } else if (KEY_EQ("day")) {
                err = proven_u8str_append_fmt_grow(alloc, str, fmt_buf, PROVEN_ARG(dt.day)).err;
            } else if (KEY_EQ("hour")) {
                err = proven_u8str_append_fmt_grow(alloc, str, fmt_buf, PROVEN_ARG(dt.hour)).err;
            } else if (KEY_EQ("min")) {
                err = proven_u8str_append_fmt_grow(alloc, str, fmt_buf, PROVEN_ARG(dt.min)).err;
            } else if (KEY_EQ("sec")) {
                err = proven_u8str_append_fmt_grow(alloc, str, fmt_buf, PROVEN_ARG(dt.sec)).err;
            } else if (KEY_EQ("ms")) {
                err = proven_u8str_append_fmt_grow(alloc, str, fmt_buf, PROVEN_ARG(dt.ms)).err;
            } else if (KEY_EQ("wday_num")) {
                err = proven_u8str_append_fmt_grow(alloc, str, fmt_buf, PROVEN_ARG(dt.weekday)).err;
            } else if (KEY_EQ("Month") && locale->month_names) {
                if (dt.month >= 1 && dt.month <= 12) {
                    err = proven_u8str_append_fmt_grow(alloc, str, fmt_buf, PROVEN_ARG(locale->month_names[dt.month - 1])).err;
                }
            } else if (KEY_EQ("mon") && locale->month_short_names) {
                if (dt.month >= 1 && dt.month <= 12) {
                    err = proven_u8str_append_fmt_grow(alloc, str, fmt_buf, PROVEN_ARG(locale->month_short_names[dt.month - 1])).err;
                }
            } else if (KEY_EQ("Weekday") && locale->weekday_names) {
                if (dt.weekday <= 6) {
                    err = proven_u8str_append_fmt_grow(alloc, str, fmt_buf, PROVEN_ARG(locale->weekday_names[dt.weekday])).err;
                }
            } else if (KEY_EQ("wday") && locale->weekday_short_names) {
                if (dt.weekday <= 6) {
                    err = proven_u8str_append_fmt_grow(alloc, str, fmt_buf, PROVEN_ARG(locale->weekday_short_names[dt.weekday])).err;
                }
            } else {
                err = proven_u8str_append_byte(alloc, str, '{');
                if (PROVEN_IS_OK(err)) {
                    for (proven_size_t i = 0; i < key_len; i++) {
                        err = proven_u8str_append_byte(alloc, str, (proven_u8)key_start[i]);
                        if (!PROVEN_IS_OK(err)) return err;
                    }
                    if (spec_end && spec_end > spec_start) {
                        for (const char *s = spec_start; s < spec_end; s++) {
                            err = proven_u8str_append_byte(alloc, str, (proven_u8)*s);
                            if (!PROVEN_IS_OK(err)) return err;
                        }
                    }
                    err = proven_u8str_append_byte(alloc, str, '}');
                    if (!PROVEN_IS_OK(err)) return err;
                }
            }
            if (!PROVEN_IS_OK(err)) return err;
            #undef KEY_EQ
            
        } else if (*p == '}') {
            p++;
            if (*p == '}') {
                proven_err_t err = proven_u8str_append_byte(alloc, str, '}');
                if (!PROVEN_IS_OK(err)) return err;
                p++;
            } else {
                proven_err_t err = proven_u8str_append_byte(alloc, str, '}');
                if (!PROVEN_IS_OK(err)) return err;
            }
        } else {
            proven_err_t err = proven_u8str_append_byte(alloc, str, (proven_u8)*p);
            if (!PROVEN_IS_OK(err)) return err;
            p++;
        }
    }
    return PROVEN_OK;
}

#ifndef PROVEN_NO_U16STR

proven_err_t proven_time_u16_fmt(proven_allocator_t alloc, proven_u16str_t *str, proven_datetime_t dt, const proven_time_locale_t *locale, const char *fmt) {
    if (!str || !fmt) return PROVEN_ERR_INVALID_ARG;

    /* One formatter, two encodings. Render through the u8 path - which delegates every field
     * to the fmt.h spec engine, so the whole {} grammar (fill, align, width) is honoured for
     * numeric and named fields alike - then transcode the result to UTF-16. The former
     * hand-rolled u16 parser recognised only ":0>N" and silently dropped every other spec.
     *
     * Transcode, not widen: this used to copy each UTF-8 BYTE into a code unit, on the grounds
     * that all time output is single-byte. The digits and the built-in English names are, but
     * the locale is the caller's, and a Korean weekday name came out as three units per
     * syllable instead of one. */
    proven_result_u8str_t tmp = proven_u8str_create(alloc, 64);
    if (!PROVEN_IS_OK(tmp.err)) return tmp.err;

    proven_err_t err = proven_time_u8_fmt(alloc, &tmp.value, dt, locale, fmt);
    if (PROVEN_IS_OK(err)) {
        err = proven_utf8_append_to_u16str(alloc, str, proven_u8str_as_view(&tmp.value));
    }

    proven_u8str_destroy(alloc, &tmp.value);
    return err;
}

#endif /* PROVEN_NO_U16STR */

static proven_u8 calc_weekday(proven_i32 year, proven_u8 month, proven_u8 day) {
    if (month < 1 || month > 12) return 0;
    static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    int y = year - (month < 3);
    int w = (y + y/4 - y/100 + y/400 + t[month-1] + day) % 7;
    // Adding 7 maps negative remainders into [0, 6].
    if (w < 0) w += 7;
    return (proven_u8)w;
}

proven_time_t proven_time_now(void) {
    return (proven_time_t)proven_sys_time_now_ns();
}

proven_time_t proven_time_monotonic_now(void) {
    return (proven_time_t)proven_sys_time_monotonic_ns();
}

proven_time_t proven_time_process_cpu(void) {
    return (proven_time_t)proven_sys_time_process_ns();
}

proven_datetime_t proven_time_breakdown(proven_time_t time_ns) {
    proven_i64 seconds = time_ns / (proven_i64)1000000000;
    proven_i64 nsec = time_ns % (proven_i64)1000000000;
    
    if (nsec < 0) {
        nsec += 1000000000;
        seconds -= 1;
    }
    
    proven_u32 ms = (proven_u32)(nsec / 1000000);

    // Simple Civil Date algorithm (Howard Hinnant) 
    proven_i64 days = seconds / 86400;
    proven_i64 rem = seconds % 86400;
    
    if (rem < 0) {
        rem += 86400;
        days -= 1;
    }

    proven_datetime_t dt;
    dt.hour = (proven_u8)(rem / 3600);
    dt.min = (proven_u8)((rem % 3600) / 60);
    dt.sec = (proven_u8)(rem % 60);
    dt.ms = ms;

    // Days since UNIX epoch (1970-01-01)
    // 719468 is days from 0000-03-01 to 1970-01-01
    proven_i64 z = days + 719468;
    proven_i64 era = (z >= 0 ? z : z - 146096) / 146097;
    proven_i64 doe = (z - era * 146097);
    proven_i64 yoe = (doe - doe/1460 + doe/36524 - doe/146096) / 365;
    proven_i64 y = yoe + era * 400;
    proven_i64 doy = doe - (365*yoe + yoe/4 - yoe/100);
    proven_i64 mp = (5*doy + 2)/153;
    proven_i64 d = doy - (153*mp + 2)/5 + 1;
    proven_i64 m = mp < 10 ? mp + 3 : mp - 9;
    y += (m <= 2);

    dt.year = (proven_i32)y;
    dt.month = (proven_u8)m;
    dt.day = (proven_u8)d;
    
    proven_i64 w = (days + 4) % 7;
    if (w < 0) w += 7;
    dt.weekday = (proven_u8)w;
    
    return dt;
}

#define TIME_SEC ((proven_i64)1000000000)

/* Days since 1970-01-01, for a year of at most four digits (RFC 3339's) or proven_time_t's. */
static proven_i64 time_days(proven_i64 y, int m, int d) {
    y -= m <= 2;
    const proven_i64 era = (y >= 0 ? y : y - 399) / 400;
    const proven_i64 yoe = y - era * 400;
    const proven_i64 doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

static int time_month_days(proven_i64 y, int m) {
    static const proven_u8 days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return days[m - 1] + (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0) ? 1 : 0);
}

/* sec seconds and 0 <= ns < 10^9 past them, if proven_time_t holds it: the lowest second is held only
 * in part, so the product is not made there. */
static proven_err_t time_join(proven_i64 sec, proven_i64 ns, proven_time_t *out) {
    const proven_i64 lo = INT64_MIN / TIME_SEC - 1, hi = INT64_MAX / TIME_SEC;     /* floor of each end */
    if (sec < lo || sec > hi) return PROVEN_ERR_OVERFLOW;
    if (sec == hi && ns > INT64_MAX % TIME_SEC) return PROVEN_ERR_OVERFLOW;
    if (sec == lo) {
        const proven_i64 least = TIME_SEC + INT64_MIN % TIME_SEC;                  /* the fraction of INT64_MIN's second */
        if (ns < least) return PROVEN_ERR_OVERFLOW;
        *out = INT64_MIN + (ns - least);
        return PROVEN_OK;
    }
    *out = sec * TIME_SEC + ns;
    return PROVEN_OK;
}

proven_err_t proven_time_from_datetime(const proven_datetime_t *utc, proven_time_t *out) {
    if (!utc || !out) return PROVEN_ERR_INVALID_ARG;
    const proven_datetime_t t = *utc;
    if (t.month < 1 || t.month > 12 || t.day < 1 || t.day > time_month_days(t.year, t.month) || t.hour > 23 || t.min > 59 || t.ms > 999) return PROVEN_ERR_INVALID_ARG;
    if (t.sec > 60 || (t.sec == 60 && (t.hour != 23 || t.min != 59))) return PROVEN_ERR_INVALID_ARG;
    const proven_i64 sec = time_days(t.year, t.month, t.day) * 86400 + t.hour * 3600 + t.min * 60 + t.sec;
    return time_join(sec, (proven_i64)t.ms * 1000000, out);
}

proven_err_t proven_time_add(proven_time_t t, proven_time_t ns, proven_time_t *out) {
    if (!out) return PROVEN_ERR_INVALID_ARG;
    if (ns > 0 ? t > INT64_MAX - ns : t < INT64_MIN - ns) return PROVEN_ERR_OVERFLOW;
    *out = t + ns;
    return PROVEN_OK;
}

proven_err_t proven_time_diff(proven_time_t a, proven_time_t b, proven_time_t *out) {
    if (!out) return PROVEN_ERR_INVALID_ARG;
    if (b < 0 ? a > INT64_MAX + b : a < INT64_MIN + b) return PROVEN_ERR_OVERFLOW;
    *out = a - b;
    return PROVEN_OK;
}

static proven_byte_t *time_put(proven_byte_t *p, unsigned v, int width) {
    for (int i = width; i-- > 0; v /= 10) p[i] = (proven_byte_t)('0' + v % 10);
    return p + width;
}

proven_err_t proven_time_rfc3339_format(proven_time_t t, int offset_min, int digits, proven_byte_t *out, proven_size_t cap, proven_size_t *len) {
    if (!out || offset_min < -1439 || offset_min > 1439 || digits < 0 || digits > 9) return PROVEN_ERR_INVALID_ARG;
    const proven_size_t n = 19 + (digits ? 1 + (proven_size_t)digits : 0) + (offset_min ? 6 : 1);
    if (cap < n + 1) return PROVEN_ERR_OUT_OF_BOUNDS;
    proven_i64 ns = t % TIME_SEC, sec = t / TIME_SEC;
    if (ns < 0) { ns += TIME_SEC; sec--; }
    /* The offset is added to the second, which has the room: proven_time_t may not. The years at
     * both ends have four digits with any offset. */
    const proven_i64 local = sec + (proven_i64)offset_min * 60;
    const proven_datetime_t d = proven_time_breakdown(local >= INT64_MAX / TIME_SEC ? (local - 146097 * (proven_i64)86400) * TIME_SEC
                                                      : local <= INT64_MIN / TIME_SEC ? (local + 146097 * (proven_i64)86400) * TIME_SEC : local * TIME_SEC);
    const int year = d.year + (local >= INT64_MAX / TIME_SEC ? 400 : local <= INT64_MIN / TIME_SEC ? -400 : 0);      /* the calendar repeats every 146,097 days */
    proven_byte_t *p = time_put(out, (unsigned)year, 4);
    *p++ = '-'; p = time_put(p, d.month, 2); *p++ = '-'; p = time_put(p, d.day, 2);
    *p++ = 'T'; p = time_put(p, d.hour, 2); *p++ = ':'; p = time_put(p, d.min, 2); *p++ = ':'; p = time_put(p, d.sec, 2);
    if (digits) {
        unsigned f = (unsigned)ns;
        for (int i = digits; i < 9; ++i) f /= 10;
        *p++ = '.'; p = time_put(p, f, digits);
    }
    if (offset_min) {
        const unsigned o = (unsigned)(offset_min < 0 ? -offset_min : offset_min);
        *p++ = offset_min < 0 ? '-' : '+'; p = time_put(p, o / 60, 2); *p++ = ':'; p = time_put(p, o % 60, 2);
    } else *p++ = 'Z';
    *p = 0;
    if (len) *len = n;
    return PROVEN_OK;
}

/* `width` digits at p, or -1. */
static int time_digits(const proven_byte_t *p, int width) {
    int v = 0;
    for (int i = 0; i < width; ++i) {
        if (p[i] < '0' || p[i] > '9') return -1;
        v = v * 10 + (p[i] - '0');
    }
    return v;
}

proven_err_t proven_time_rfc3339_parse(proven_u8str_view_t text, proven_time_t *out, int *offset_min) {
    if (!out || (text.size > 0 && !text.ptr)) return PROVEN_ERR_INVALID_ARG;
    const proven_byte_t *p = text.ptr, *const end = text.size ? p + text.size : p;
    if (text.size < 20) return PROVEN_ERR_INVALID_FORMAT;
    const int y = time_digits(p, 4), mo = time_digits(p + 5, 2), d = time_digits(p + 8, 2);
    const int h = time_digits(p + 11, 2), mi = time_digits(p + 14, 2), s = time_digits(p + 17, 2);
    if (p[4] != '-' || p[7] != '-' || (p[10] != 'T' && p[10] != 't') || p[13] != ':' || p[16] != ':') return PROVEN_ERR_INVALID_FORMAT;
    if (y < 0 || mo < 1 || mo > 12 || d < 1 || d > time_month_days(y, mo) || h < 0 || h > 23 || mi < 0 || mi > 59 || s < 0 || s > 60) return PROVEN_ERR_INVALID_FORMAT;
    p += 19;
    proven_i64 ns = 0;
    if (*p == '.') {
        int n = 0;
        for (++p; p < end && *p >= '0' && *p <= '9'; ++p, ++n) if (n < 9) ns = ns * 10 + (*p - '0');
        if (n == 0) return PROVEN_ERR_INVALID_FORMAT;
        for (; n < 9; ++n) ns *= 10;
    }
    int off = 0;
    if (end - p == 1 && (*p == 'Z' || *p == 'z')) off = 0;
    else if (end - p == 6 && (*p == '+' || *p == '-') && p[3] == ':') {
        const int oh = time_digits(p + 1, 2), om = time_digits(p + 4, 2);
        if (oh < 0 || oh > 23 || om < 0 || om > 59) return PROVEN_ERR_INVALID_FORMAT;
        off = (oh * 60 + om) * (*p == '-' ? -1 : 1);
    } else return PROVEN_ERR_INVALID_FORMAT;
    const proven_i64 sec = time_days(y, mo, d) * 86400 + h * 3600 + mi * 60 + s - (proven_i64)off * 60;
    /* A leap second is 23:59:60 UTC: the second it reads as begins a UTC day. */
    if (s == 60 && sec % 86400 != 0) return PROVEN_ERR_INVALID_FORMAT;
    proven_time_t t;
    const proven_err_t e = time_join(sec, ns, &t);
    if (e != PROVEN_OK) return e;
    *out = t;
    if (offset_min) *offset_min = off;
    return PROVEN_OK;
}

proven_datetime_t proven_time_now_datetime(void) {
    proven_sys_datetime_t sdt;
    proven_sys_time_now_local(&sdt);
    
    proven_datetime_t dt;
    dt.year = (proven_i32)sdt.year;
    dt.month = (proven_u8)sdt.month;
    dt.day = (proven_u8)sdt.day;
    dt.hour = (proven_u8)sdt.hour;
    dt.min = (proven_u8)sdt.min;
    dt.sec = (proven_u8)sdt.sec;
    dt.ms = (proven_u32)sdt.ms;
    dt.weekday = calc_weekday(dt.year, dt.month, dt.day);
    return dt;
}

void proven_time_sleep(proven_u32 ms) {
    proven_sys_time_sleep_ms((unsigned int)ms);
}
