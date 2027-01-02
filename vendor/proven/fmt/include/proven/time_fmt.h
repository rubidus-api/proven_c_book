/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_TIME_FMT_H
#define PROVEN_TIME_FMT_H

#include "proven/time.h"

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

#endif /* PROVEN_TIME_FMT_H */
