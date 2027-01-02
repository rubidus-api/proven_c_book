/* SPDX-License-Identifier: MIT */
#if !defined(_WIN32) && !defined(_WIN64)
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include "proven_sys_time.h"

/* Days since 1970-01-01 (Howard Hinnant civil-from-days / days-from-civil). */
static long long time_days_from_civil(long long y, int m, int d) {
    y -= (m <= 2);
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const long long yoe = y - era * 400;
    const long long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

static int time_offset_from_civil(long long uy, int um, int ud, int uh, int umi, int us,
                                  long long ly, int lm, int ld, int lh, int lmi, int ls,
                                  int *out_offset_min) {
    const long long uday = time_days_from_civil(uy, um, ud);
    const long long lday = time_days_from_civil(ly, lm, ld);
    const long long off_sec = (lday - uday) * 86400 + (lh - uh) * 3600 + (lmi - umi) * 60 + (ls - us);
    const long long off = off_sec / 60;
    if (off < -1439 || off > 1439) return -1;
    if (out_offset_min) *out_offset_min = (int)off;
    return 0;
}

#if defined(_WIN32) || defined(_WIN64)
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#elif _WIN32_WINNT < 0x0600
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

unsigned long long proven_sys_time_now_ns(void) {
    // Windows: Use FileTime to match Unix Epoch
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER ull;
    ull.LowPart = ft.dwLowDateTime;
    ull.HighPart = ft.dwHighDateTime;
    // 100-ns intervals since 1601 to ns since 1970
    return (ull.QuadPart - 116444736000000000ULL) * 100;
}

unsigned long long proven_sys_time_monotonic_ns(void) {
    /* The frequency is fixed at boot and the call cannot fail on any Windows this builds for.
     * Whole seconds and the remainder are scaled separately: counter * 1e9 overflows 64 bits
     * after a few minutes at a 10 MHz frequency. */
    LARGE_INTEGER freq, count;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&count);
    unsigned long long f = (unsigned long long)freq.QuadPart;
    unsigned long long c = (unsigned long long)count.QuadPart;
    return (c / f) * 1000000000ULL + ((c % f) * 1000000000ULL) / f;
}

long long proven_sys_time_process_ns(void) {
    FILETIME made, ended, kernel, user;
    if (!GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user)) return -1;
    const unsigned long long k = ((unsigned long long)kernel.dwHighDateTime << 32) | kernel.dwLowDateTime;
    const unsigned long long u = ((unsigned long long)user.dwHighDateTime << 32) | user.dwLowDateTime;
    return (long long)((k + u) * 100);
}

void proven_sys_time_now_local(proven_sys_datetime_t *out_dt) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    out_dt->year = st.wYear;
    out_dt->month = st.wMonth;
    out_dt->day = st.wDay;
    out_dt->hour = st.wHour;
    out_dt->min = st.wMinute;
    out_dt->sec = st.wSecond;
    out_dt->ms = st.wMilliseconds;
}

static void time_civil_from_days(long long days, int *oy, int *om, int *od) {
    const long long z = days + 719468;
    const long long era = (z >= 0 ? z : z - 146096) / 146097;
    const long long doe = z - era * 146097;
    const long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long y = yoe + era * 400;
    const long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const long long mp = (5 * doy + 2) / 153;
    const long long d = doy - (153 * mp + 2) / 5 + 1;
    const long long m = mp < 10 ? mp + 3 : mp - 9;
    y += (m <= 2);
    *oy = (int)y;
    *om = (int)m;
    *od = (int)d;
}

int proven_sys_time_utc_to_local(long long sec, int ms, proven_sys_datetime_t *out_dt, int *out_offset_min) {
    long long days = sec / 86400;
    long long rem = sec % 86400;
    if (rem < 0) { rem += 86400; days -= 1; }
    int uy = 0, um = 0, ud = 0;
    time_civil_from_days(days, &uy, &um, &ud);
    if (uy < 1601 || uy > 30827) return -1;

    SYSTEMTIME utc_st = {0};
    utc_st.wYear = (WORD)uy;
    utc_st.wMonth = (WORD)um;
    utc_st.wDay = (WORD)ud;
    utc_st.wHour = (WORD)(rem / 3600);
    utc_st.wMinute = (WORD)((rem % 3600) / 60);
    utc_st.wSecond = (WORD)(rem % 60);
    utc_st.wMilliseconds = (WORD)(ms >= 0 && ms <= 999 ? ms : 0);

    TIME_ZONE_INFORMATION tzi;
    SYSTEMTIME loc_st;
    BOOL ok;
    if (GetTimeZoneInformationForYear(utc_st.wYear, NULL, &tzi)) {
        ok = SystemTimeToTzSpecificLocalTime(&tzi, &utc_st, &loc_st);
    } else {
        ok = SystemTimeToTzSpecificLocalTime(NULL, &utc_st, &loc_st);
    }
    if (!ok) return -1;

    int off = 0;
    if (time_offset_from_civil(utc_st.wYear, utc_st.wMonth, utc_st.wDay, utc_st.wHour, utc_st.wMinute, utc_st.wSecond,
                               loc_st.wYear, loc_st.wMonth, loc_st.wDay, loc_st.wHour, loc_st.wMinute, loc_st.wSecond,
                               &off) != 0) {
        return -1;
    }
    if (out_dt) {
        out_dt->year = loc_st.wYear;
        out_dt->month = loc_st.wMonth;
        out_dt->day = loc_st.wDay;
        out_dt->hour = loc_st.wHour;
        out_dt->min = loc_st.wMinute;
        out_dt->sec = loc_st.wSecond;
        out_dt->ms = loc_st.wMilliseconds;
    }
    if (out_offset_min) *out_offset_min = off;
    return 0;
}

void proven_sys_time_sleep_ms(unsigned int ms) {
    Sleep(ms);
}
#else
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <sys/time.h>

unsigned long long proven_sys_time_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (unsigned long long)ts.tv_sec * 1000000000ULL + (unsigned long long)ts.tv_nsec;
}

unsigned long long proven_sys_time_monotonic_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000000000ULL + (unsigned long long)ts.tv_nsec;
}

long long proven_sys_time_process_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) != 0) return -1;
    return (long long)ts.tv_sec * 1000000000 + ts.tv_nsec;
}

void proven_sys_time_now_local(proven_sys_datetime_t *out_dt) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    struct tm tm_val;
    localtime_r(&tv.tv_sec, &tm_val);
    
    out_dt->year = tm_val.tm_year + 1900;
    out_dt->month = tm_val.tm_mon + 1;
    out_dt->day = tm_val.tm_mday;
    out_dt->hour = tm_val.tm_hour;
    out_dt->min = tm_val.tm_min;
    out_dt->sec = tm_val.tm_sec;
    out_dt->ms = (int)(tv.tv_usec / 1000);
}

int proven_sys_time_utc_to_local(long long sec, int ms, proven_sys_datetime_t *out_dt, int *out_offset_min) {
    time_t ts = (time_t)sec;
    if ((long long)ts != sec) return -1;
    struct tm utc_tm, loc_tm;
    if (!gmtime_r(&ts, &utc_tm) || !localtime_r(&ts, &loc_tm)) return -1;

    int off = 0;
    if (time_offset_from_civil((long long)utc_tm.tm_year + 1900, utc_tm.tm_mon + 1, utc_tm.tm_mday,
                               utc_tm.tm_hour, utc_tm.tm_min, utc_tm.tm_sec,
                               (long long)loc_tm.tm_year + 1900, loc_tm.tm_mon + 1, loc_tm.tm_mday,
                               loc_tm.tm_hour, loc_tm.tm_min, loc_tm.tm_sec, &off) != 0) {
        return -1;
    }
    if (out_dt) {
        out_dt->year = loc_tm.tm_year + 1900;
        out_dt->month = loc_tm.tm_mon + 1;
        out_dt->day = loc_tm.tm_mday;
        out_dt->hour = loc_tm.tm_hour;
        out_dt->min = loc_tm.tm_min;
        out_dt->sec = loc_tm.tm_sec;
        out_dt->ms = (ms >= 0 && ms <= 999) ? ms : 0;
    }
    if (out_offset_min) *out_offset_min = off;
    return 0;
}

void proven_sys_time_sleep_ms(unsigned int ms) {
    struct timespec req;
    req.tv_sec = (time_t)(ms / 1000);
    req.tv_nsec = (long)((ms % 1000) * 1000000UL);
    while (nanosleep(&req, &req) != 0 && errno == EINTR) {
        /* the rest of it, after a signal */
    }
}
#endif
