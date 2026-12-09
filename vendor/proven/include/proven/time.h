/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_TIME_H
#define PROVEN_TIME_H

#include "types.h"
#include "error.h"
#include "u8str.h"
#ifndef PROVEN_NO_U16STR
#include "u16str.h"
#endif

/**
 * @brief High-precision timestamp in nanoseconds since UNIX epoch.
 */
typedef proven_i64 proven_time_t;

/**
 * @brief Human-readable broken-down time.
 */
typedef struct {
    proven_i32 year;    /**< Year (e.g., 2026) */
    proven_u8  month;   /**< Month of the year [1, 12] */
    proven_u8  day;     /**< Day of the month [1, 31] */
    proven_u8  hour;    /**< Hours since midnight [0, 23] */
    proven_u8  min;     /**< Minutes after the hour [0, 59] */
    proven_u8  sec;     /**< Seconds after the minute [0, 60] */
    proven_u32 ms;      /**< Milliseconds after the second [0, 999] */
    proven_u8  weekday; /**< Day of the week [0, 6] (0 = Sunday) */
} proven_datetime_t;

/**
 * @brief Locale configuration for time formatting.
 */
typedef struct {
    const proven_u8str_view_t *month_names;          /**< Array of 12 full month name views */
    const proven_u8str_view_t *month_short_names;    /**< Array of 12 short month name views */
    const proven_u8str_view_t *weekday_names;        /**< Array of 7 full weekday name views */
    const proven_u8str_view_t *weekday_short_names;  /**< Array of 7 short weekday name views */
} proven_time_locale_t;

/**
 * @brief Default English locale instance.
 */
extern const proven_time_locale_t proven_time_locale_en;

/**
 * @brief Formats a datetime struct into a string using a custom format.
 * 
 * Supports dynamic field insertion with formatting specifiers matching `fmt.h`.
 * Keys available:
 * - {year}, {month}, {day}, {hour}, {min}, {sec}, {ms}, {wday_num}
 * - {Month}, {mon} (Requires locale)
 * - {Weekday}, {wday} (Requires locale)
 * 
 * Example:
 *   proven_time_u8_fmt(alloc, &str, dt, &proven_time_locale_en, "{year}-{month:0>2}-{day:0>2} {Weekday}");
 * 
 * @param alloc  Allocator to use for expanding the string.
 * @param str    String to append the formatted text to.
 * @param dt     Datetime struct containing the time data.
 * @param locale Locale to use. If NULL, defaults to `proven_time_locale_en`.
 * @param fmt    The format string layout.
 * @return proven_err_t PROVEN_OK on success.
 */
proven_err_t proven_time_u8_fmt(proven_allocator_t alloc, proven_u8str_t *str, proven_datetime_t dt, const proven_time_locale_t *locale, const char *fmt);

/**
 * @brief Formats a datetime struct into a u16 string.
 */
#ifndef PROVEN_NO_U16STR
proven_err_t proven_time_u16_fmt(proven_allocator_t alloc, proven_u16str_t *str, proven_datetime_t dt, const proven_time_locale_t *locale, const char *fmt);
#endif

/**
 * @brief The wall clock: nanoseconds since the Unix epoch.
 *
 * This is the clock that has a date. It is also the clock that is set - by NTP, by an
 * administrator - and it steps, forwards or backwards, when that happens. Break it down or
 * format it; do not measure with it.
 */
[[nodiscard]]
proven_time_t proven_time_now(void);

/**
 * @brief The monotonic clock: nanoseconds from an origin that is fixed for the life of the
 *        process and means nothing outside it.
 *
 * It never goes backwards and nobody sets it, so the difference of two readings is an elapsed
 * time. That is all it is for: a duration, a timeout, a deadline. The value has no date - do not
 * pass it to proven_time_breakdown - and it cannot be compared with another process's reading
 * or stored for a later run.
 *
 * In a freestanding build there is no clock to read and this returns 0, as proven_time_now does.
 */
[[nodiscard]]
proven_time_t proven_time_monotonic_now(void);

/**
 * @brief The processor time this process has used, in nanoseconds: all its threads, and what the
 *        system did for it. -1 when the system does not say, and in a freestanding build.
 *
 * It stands still while the process waits. Windows counts it in steps of a timer tick, about 15 ms.
 */
[[nodiscard]]
proven_time_t proven_time_process_cpu(void);

/**
 * @brief Convert nanoseconds since epoch to broken-down UTC time.
 */
[[nodiscard]]
proven_datetime_t proven_time_breakdown(proven_time_t time_ns);

/**
 * @brief A UTC date to nanoseconds since the epoch: proven_time_breakdown's inverse (C's timegm, but
 *        a field out of range is an error and is never carried into the next).
 *
 * Proleptic Gregorian. `weekday` is not read. A second of 60 is allowed at 23:59 only, a leap
 * second, and is the second after it. What proven_time_t holds runs from
 * 1677-09-21T00:12:43.145224192Z to 2262-04-11T23:47:16.854775807Z.
 *
 * @return PROVEN_ERR_INVALID_ARG for NULL or a field out of range (30 February, hour 24, 1,000 ms);
 *         PROVEN_ERR_OVERFLOW for a date proven_time_t cannot hold. `*out` is then unchanged.
 */
[[nodiscard]]
proven_err_t proven_time_from_datetime(const proven_datetime_t *utc, proven_time_t *out);

/** @brief `t` + `ns`. @return PROVEN_ERR_OVERFLOW, `*out` unchanged; PROVEN_ERR_INVALID_ARG for a NULL `out`. */
[[nodiscard]]
proven_err_t proven_time_add(proven_time_t t, proven_time_t ns, proven_time_t *out);

/** @brief `a` - `b`, the nanoseconds from `b` to `a`. @return as proven_time_add. */
[[nodiscard]]
proven_err_t proven_time_diff(proven_time_t a, proven_time_t b, proven_time_t *out);

/** @brief Room for the longest RFC 3339 text proven_time_rfc3339_format writes, and a NUL. */
#define PROVEN_TIME_RFC3339_SIZE ((proven_size_t)36)

/**
 * @brief Write a time as RFC 3339, `2026-11-30T09:15:00.250Z`, and a NUL.
 *
 * @param offset_min  Minutes east of UTC to write it in, -1439 to 1439; 0 writes `Z`.
 * @param digits      Digits of the second's fraction, 0 to 9: cut, not rounded.
 * @param len         Out, may be NULL: the length without the NUL.
 * @return PROVEN_ERR_INVALID_ARG; PROVEN_ERR_OUT_OF_BOUNDS when `cap` is too small, nothing
 *         written. PROVEN_TIME_RFC3339_SIZE is always enough.
 */
[[nodiscard]]
proven_err_t proven_time_rfc3339_format(proven_time_t t, int offset_min, int digits, proven_byte_t *out, proven_size_t cap, proven_size_t *len);

/**
 * @brief Read a whole RFC 3339 text: `T` or `t`, `Z` or `z` or an offset, a fraction of any length
 *        (past nine digits cut). A space for the `T`, no offset, and ISO 8601's other forms are
 *        refused. 23:59:60 UTC, a leap second, reads as the second after it; 60 anywhere else is
 *        refused.
 *
 * @param offset_min  Out, may be NULL: the offset written, in minutes east; `-00:00` (the local
 *                    offset unknown) reads as 0.
 * @return PROVEN_ERR_INVALID_FORMAT; PROVEN_ERR_OVERFLOW for a well-formed time proven_time_t cannot
 *         hold; PROVEN_ERR_INVALID_ARG for NULL. Nothing is then written.
 */
[[nodiscard]]
proven_err_t proven_time_rfc3339_parse(proven_u8str_view_t text, proven_time_t *out, int *offset_min);

/**
 * @brief Get the current local time as broken-down structure.
 */
[[nodiscard]]
proven_datetime_t proven_time_now_datetime(void);

/**
 * @brief Sleep for a specified duration in milliseconds.
 */
void proven_time_sleep(proven_u32 ms);

#endif /* PROVEN_TIME_H */
