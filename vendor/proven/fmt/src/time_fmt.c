/* SPDX-License-Identifier: MIT */
#include "proven/time.h"
#include "proven/utf.h"
#include "proven/u8str.h"
#include "proven/fmt.h"
#include "proven/time_fmt.h"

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
