/* SPDX-License-Identifier: MIT */
#include "decimal_internal.h"
#define PROVEN_DECIMAL_INPUT
#include "float_decimal_tables.h"

typedef struct {
    bool negative;
    bool is_zero;
    bool mantissa_fits_u64;
    bool significand_sticky;
    proven_u64 mantissa_u64;
    proven_u64 leading19;           /* the first 19 significant digits, when there are more */
    proven_size_t significant_digits;
    proven_i64 exp10;
    proven_size_t digits_total;
    proven_size_t frac_digits;
    proven_size_t first_nonzero;
    proven_size_t last_nonzero;
    proven_float_bigint_t significand;
} proven_float_decimal_number_t;

typedef enum {
    PROVEN_FLOAT_FAST_PATH_UNSUPPORTED = 0,
    PROVEN_FLOAT_FAST_PATH_UNCERTAIN,
    PROVEN_FLOAT_FAST_PATH_SUCCESS,
} proven_float_fast_path_result_t;

typedef enum {
    PROVEN_FLOAT_EISEL_LEMIRE_CANDIDATE_PRODUCT = 0,
} proven_float_eisel_lemire_candidate_mode_t;

typedef struct {
    proven_float_eisel_lemire_candidate_mode_t mode;
    proven_u128_parts_t wide;
    proven_i64 exp2;
} proven_float_eisel_lemire_candidate_plan_t;

static proven_u8 proven_float_ascii_lower(proven_u8 ch) {
    if (ch >= (proven_u8)'A' && ch <= (proven_u8)'Z') {
        return (proven_u8)(ch - (proven_u8)'A' + (proven_u8)'a');
    }
    return ch;
}

static bool proven_float_match_keyword(const proven_u8 *input, proven_size_t len, const char *word, proven_size_t *matched_len) {
    proven_size_t i = 0;
    while (word[i] != '\0') {
        if (i >= len) {
            return false;
        }
        if (proven_float_ascii_lower(input[i]) != (proven_u8)word[i]) {
            return false;
        }
        ++i;
    }
    *matched_len = i;
    return true;
}

#define PROVEN_FLOAT_EXP10_PARSE_CLAMP 1000000ll

static proven_i64 proven_float_exp10_accumulate_clamped(proven_i64 current, proven_u8 digit) {
    const proven_i64 clamp = PROVEN_FLOAT_EXP10_PARSE_CLAMP;
    if (current >= clamp) {
        return clamp;
    }
    if (current > (clamp - (proven_i64)digit) / 10ll) {
        return clamp;
    }
    return current * 10ll + (proven_i64)digit;
}

/*
 * floor(k * log2(10)), in integers only.
 *
 * This used to go through `long double`, which is the one type in C whose width
 * is not the same on every target the library builds for: 80-bit on x86, 128-bit
 * on aarch64, and a plain 64-bit double on armhf and MSVC. The estimate happened
 * to come out identical on all of them - verified over the entire input range
 * this can see, k in [-1000900, 1000900] (the exp10 clamp plus the digit cap) -
 * so nothing was ever wrong. But a correctness-critical path had no business
 * depending on a type whose precision varies by platform, and on a soft-float
 * target the arithmetic pulls in libgcc routines for no reason.
 *
 * PROVEN_FLOAT_LOG2_10_Q40 is floor(log2(10) * 2^40). Over the full k range the
 * result is bit-identical to the exact floor of k * log2(10) - checked against
 * exact rational arithmetic for every k, not sampled - and |k * C| stays under
 * 3.66e18, well inside proven_i64.
 */
#define PROVEN_FLOAT_LOG2_10_Q40  ((proven_i64)3652498566964ll)
#define PROVEN_FLOAT_LOG2_10_SHIFT 40

static proven_i64 proven_float_floor_mul_log2_10(proven_i64 k) {
    const proven_i64 scale = (proven_i64)1 << PROVEN_FLOAT_LOG2_10_SHIFT;
    proven_i64 product = k * PROVEN_FLOAT_LOG2_10_Q40;
    if (product >= 0) {
        return product >> PROVEN_FLOAT_LOG2_10_SHIFT;
    }
    /* Floor, not truncate: C division rounds toward zero for negatives. */
    return -((-product + scale - 1) >> PROVEN_FLOAT_LOG2_10_SHIFT);
}

static void proven_float_decimal_binary_exp_bounds(const proven_float_decimal_number_t *decimal,
                                                   proven_size_t significant_digits,
                                                   proven_i64 *min_exp2_out,
                                                   proven_i64 *max_exp2_out) {
    proven_i64 digits = (proven_i64)significant_digits;
    proven_i64 k_min = decimal->exp10 + digits - 1;
    proven_i64 k_max = decimal->exp10 + digits;
    proven_i64 min_exp2 = proven_float_floor_mul_log2_10(k_min) - 2;
    proven_i64 max_exp2 = proven_float_floor_mul_log2_10(k_max) + 2;

    if (min_exp2 < -1074) {
        min_exp2 = -1074;
    }
    if (max_exp2 > 1023) {
        max_exp2 = 1023;
    }
    if (min_exp2 > max_exp2) {
        min_exp2 = -1074;
        max_exp2 = 1023;
    }

    *min_exp2_out = min_exp2;
    *max_exp2_out = max_exp2;
}

proven_float_parse_result_t proven_float_parse_ascii_token(const proven_u8 *input, proven_size_t len) {
    proven_float_parse_result_t out = {
        .err = PROVEN_ERR_INVALID_ARG,
        .kind = PROVEN_FLOAT_PARSE_KIND_DECIMAL,
        .negative = false,
        .consumed = 0,
        .has_nonzero_digit = false,
    };
    if (!input || len == 0) {
        return out;
    }

    proven_size_t cursor = 0;
    if (input[cursor] == (proven_u8)'-') {
        out.negative = true;
        ++cursor;
    } else if (input[cursor] == (proven_u8)'+') {
        ++cursor;
    }

    if (cursor >= len) {
        return out;
    }

    /* Every keyword starts with 'i' or 'n'; a number never does, so a number skips the three
     * keyword comparisons. */
    if (proven_float_ascii_lower(input[cursor]) == (proven_u8)'i' || proven_float_ascii_lower(input[cursor]) == (proven_u8)'n') {
        proven_size_t matched = 0;
        if (proven_float_match_keyword(input + cursor, len - cursor, "infinity", &matched) ||
            proven_float_match_keyword(input + cursor, len - cursor, "inf", &matched)) {
            out.err = PROVEN_OK;
            out.kind = PROVEN_FLOAT_PARSE_KIND_INF;
            out.consumed = cursor + matched;
            return out;
        }
        if (proven_float_match_keyword(input + cursor, len - cursor, "nan", &matched)) {
            proven_size_t end = cursor + matched;
            if (end < len && input[end] == (proven_u8)'(') {
                ++end;
                while (end < len && input[end] != (proven_u8)')') {
                    ++end;
                }
                if (end < len && input[end] == (proven_u8)')') {
                    ++end;
                } else {
                    return out;
                }
            }
            out.err = PROVEN_OK;
            out.kind = PROVEN_FLOAT_PARSE_KIND_NAN;
            out.consumed = end;
            return out;
        }
    }

    bool found_digit = false;
    bool has_nonzero_digit = false;

    while (cursor < len && input[cursor] >= (proven_u8)'0' && input[cursor] <= (proven_u8)'9') {
        found_digit = true;
        if (input[cursor] != (proven_u8)'0') {
            has_nonzero_digit = true;
        }
        ++cursor;
    }

    if (cursor < len && input[cursor] == (proven_u8)'.') {
        ++cursor;
        while (cursor < len && input[cursor] >= (proven_u8)'0' && input[cursor] <= (proven_u8)'9') {
            found_digit = true;
            if (input[cursor] != (proven_u8)'0') {
                has_nonzero_digit = true;
            }
            ++cursor;
        }
    }

    if (!found_digit) {
        return out;
    }

    if (cursor < len && (input[cursor] == (proven_u8)'e' || input[cursor] == (proven_u8)'E')) {
        proven_size_t exp_anchor = cursor;
        ++cursor;

        if (cursor < len && (input[cursor] == (proven_u8)'+' || input[cursor] == (proven_u8)'-')) {
            ++cursor;
        }

        if (cursor >= len || input[cursor] < (proven_u8)'0' || input[cursor] > (proven_u8)'9') {
            /*
             * An `e`/`E` not followed by a valid exponent is not part of the
             * number. Match strtod: rewind to the `e` and accept the mantissa
             * parsed so far instead of rejecting the whole token.
             */
            cursor = exp_anchor;
        } else {
            while (cursor < len && input[cursor] >= (proven_u8)'0' && input[cursor] <= (proven_u8)'9') {
                ++cursor;
            }
        }
    }

    out.err = PROVEN_OK;
    out.kind = PROVEN_FLOAT_PARSE_KIND_DECIMAL;
    out.consumed = cursor;
    out.has_nonzero_digit = has_nonzero_digit;
    return out;
}

static double proven_float_from_bits(proven_u64 bits) {
    double value = 0.0;
    memcpy(&value, &bits, sizeof value);
    return value;
}

/*
 * The decimal's shape in one pass: the first 19 significant digits in a u64, the 20th apart, and
 * only positions after that - up to 20 digits the mantissa is exact when it fits a u64, from 21
 * it cannot fit at all. Trailing zeros are folded into exp10. The input is a token
 * proven_float_parse_ascii_token accepted. (It replaced a digit-by-digit builder with pending-
 * zero bookkeeping, 2026-09-30, after a differential run of 5 million generated tokens - signs,
 * leading and trailing zeros, points, exponents, 1-40 digits - gave identical fields.)
 */
static bool proven_float_decimal_build_number(const proven_u8 *input, proven_size_t len,
                                              proven_float_decimal_number_t *out) {
    static const proven_u64 pow10[19] = {
        1ull, 10ull, 100ull, 1000ull, 10000ull, 100000ull, 1000000ull, 10000000ull, 100000000ull,
        1000000000ull, 10000000000ull, 100000000000ull, 1000000000000ull, 10000000000000ull,
        100000000000000ull, 1000000000000000ull, 10000000000000000ull, 100000000000000000ull,
        1000000000000000000ull,
    };
    proven_size_t cursor = 0;
    bool negative = false;
    bool seen_point = false;
    proven_u64 m = 0;
    proven_size_t digits_total = 0;
    proven_size_t frac_digits = 0;
    proven_size_t first_nonzero = PROVEN_SIZE_MAX;
    proven_size_t last_nonzero = PROVEN_SIZE_MAX;
    proven_i64 explicit_exp = 0;
    proven_u32 digit20 = 0;

    if (cursor < len && (input[cursor] == (proven_u8)'+' || input[cursor] == (proven_u8)'-')) {
        negative = input[cursor] == (proven_u8)'-';
        ++cursor;
    }
    for (; cursor < len; ++cursor) {
        proven_u8 ch = input[cursor];
        proven_u32 digit = (proven_u32)(ch - (proven_u8)'0');
        if (digit < 10u) {
            if (digit != 0u) {
                if (first_nonzero == PROVEN_SIZE_MAX) {
                    first_nonzero = digits_total;
                }
                last_nonzero = digits_total;
            }
            if (first_nonzero != PROVEN_SIZE_MAX) {
                proven_size_t index = digits_total - first_nonzero;
                if (index < 19u) {
                    m = m * 10u + digit;            /* the first 19 digits; the rest only move last_nonzero */
                } else if (index == 19u) {
                    digit20 = digit;
                }
            }
            ++digits_total;
            frac_digits += seen_point ? 1u : 0u;
        } else if (ch == (proven_u8)'.') {
            seen_point = true;
        } else {
            break;                                  /* 'e' or 'E' */
        }
    }
    if (cursor < len) {
        bool exp_negative = false;
        ++cursor;
        if (cursor < len && (input[cursor] == (proven_u8)'+' || input[cursor] == (proven_u8)'-')) {
            exp_negative = input[cursor] == (proven_u8)'-';
            ++cursor;
        }
        while (cursor < len && input[cursor] >= (proven_u8)'0' && input[cursor] <= (proven_u8)'9') {
            explicit_exp = proven_float_exp10_accumulate_clamped(explicit_exp, (proven_u8)(input[cursor] - (proven_u8)'0'));
            ++cursor;
        }
        if (exp_negative) {
            explicit_exp = -explicit_exp;
        }
    }

    out->negative = negative;
    out->is_zero = first_nonzero == PROVEN_SIZE_MAX;
    out->mantissa_fits_u64 = true;
    out->significand_sticky = false;
    out->mantissa_u64 = 0;
    out->leading19 = 0;
    out->significant_digits = 0;
    out->exp10 = 0;
    if (out->is_zero) {
        return true;
    }
    {
        proven_size_t trailing_zeros = digits_total - 1u - last_nonzero;
        proven_size_t significant = last_nonzero - first_nonzero + 1u;
        if (significant == 20u) {
            /* Fits exactly when the 20-digit value is at most 2^64 - 1 = 18446744073709551615:
             * the general builder's test, digit by digit. */
            const proven_u64 cap = 1844674407370955161ull;
            if (m < cap || (m == cap && digit20 <= 5u)) {
                out->mantissa_u64 = m * 10u + digit20;
            } else {
                out->mantissa_fits_u64 = false;
            }
        } else if (significant <= 19u) {
            /* m holds the first min(19, digits from the first nonzero on) digits; drop the
             * zeros after the last nonzero one. */
            proven_size_t accumulated = digits_total - first_nonzero;
            if (accumulated > 19u) {
                accumulated = 19u;
            }
            out->mantissa_u64 = m / pow10[accumulated - significant];
        } else {
            out->mantissa_fits_u64 = false;     /* 21+ digits exceed 2^64 */
        }
        out->leading19 = m;                     /* all 19 digits accumulated when significant >= 20 */
        out->significant_digits = significant;
        out->exp10 = explicit_exp - (proven_i64)frac_digits + (proven_i64)trailing_zeros;
    }
    out->digits_total = digits_total;
    out->frac_digits = frac_digits;
    out->first_nonzero = first_nonzero;
    out->last_nonzero = last_nonzero;
    return true;
}


/*
 * Builds the exact significand from the input digits, keeping at most
 * PROVEN_FLOAT_MAX_SIGNIFICAND_DIGITS significant digits. Significant digits
 * beyond the cap are dropped: *dropped_out counts them so the caller can shift
 * exp10 to preserve magnitude, and *sticky_out records whether any dropped digit
 * was nonzero (meaning the true value is strictly above the kept significand).
 */
static bool proven_float_decimal_build_significand(const proven_u8 *input, proven_size_t len,
                                                   const proven_float_decimal_number_t *decimal,
                                                   proven_float_bigint_t *out,
                                                   proven_size_t *dropped_out, bool *sticky_out) {
    proven_size_t cursor = 0;
    proven_size_t digit_index = 0;
    proven_size_t kept = 0;
    proven_size_t dropped = 0;
    bool sticky = false;

    if (!input || !decimal || !out || !dropped_out || !sticky_out) {
        return false;
    }

    out->len = 0u;
    *dropped_out = 0u;
    *sticky_out = false;
    if (decimal->is_zero) {
        return true;
    }

    if (input[cursor] == (proven_u8)'-' || input[cursor] == (proven_u8)'+') {
        ++cursor;
    }

    while (cursor < len && input[cursor] != (proven_u8)'e' && input[cursor] != (proven_u8)'E') {
            proven_u8 ch = input[cursor];
            if (ch >= (proven_u8)'0' && ch <= (proven_u8)'9') {
                proven_u32 digit = (proven_u32)(ch - (proven_u8)'0');
                if (digit_index >= decimal->first_nonzero && digit_index <= decimal->last_nonzero) {
                    if (kept < PROVEN_FLOAT_MAX_SIGNIFICAND_DIGITS) {
                        if (!proven_float_bigint_mul_small(out, 10u) || !proven_float_bigint_add_small(out, digit)) {
                            return false;
                        }
                        ++kept;
                    } else {
                        ++dropped;
                        if (digit != 0u) {
                            sticky = true;
                        }
                    }
                }
                ++digit_index;
        }
        ++cursor;
    }

    *dropped_out = dropped;
    *sticky_out = sticky;
    return true;
}

static proven_u128_parts_t proven_float_u128_shift_u64(proven_u64 value, unsigned shift) {
    if (shift == 0u) {
        return (proven_u128_parts_t){ .lo = value, .hi = 0u };
    }
    if (shift < 64u) {
        return (proven_u128_parts_t){
            .lo = value << shift,
            .hi = value >> (64u - shift),
        };
    }
    if (shift < 128u) {
        return (proven_u128_parts_t){
            .lo = 0u,
            .hi = value << (shift - 64u),
        };
    }
    return (proven_u128_parts_t){ .lo = 0u, .hi = 0u };
}

static proven_u128_parts_t proven_float_u128_add(proven_u128_parts_t lhs, proven_u128_parts_t rhs) {
    proven_u64 lo = lhs.lo + rhs.lo;
    proven_u64 carry = lo < lhs.lo ? 1ull : 0ull;
    return (proven_u128_parts_t){
        .lo = lo,
        .hi = lhs.hi + rhs.hi + carry,
    };
}

static bool proven_float_bigint_from_adjacent_midpoint(
    proven_u64 lower_mantissa,
    proven_i64 lower_exp2,
    proven_u64 upper_mantissa,
    proven_i64 upper_exp2,
    proven_float_bigint_t *midpoint_num,
    proven_i64 *mid_exp2
) {
    proven_i64 min_exp2 = lower_exp2 < upper_exp2 ? lower_exp2 : upper_exp2;
    unsigned lower_shift = (unsigned)(lower_exp2 - min_exp2);
    unsigned upper_shift = (unsigned)(upper_exp2 - min_exp2);
    proven_u128_parts_t sum;

    if (!midpoint_num || !mid_exp2) {
        return false;
    }

    if (lower_shift == 0u && upper_shift == 0u) {
        sum.lo = lower_mantissa + upper_mantissa;
        sum.hi = (sum.lo < lower_mantissa) ? 1u : 0u;
    } else {
        sum = proven_float_u128_add(
            proven_float_u128_shift_u64(lower_mantissa, lower_shift),
            proven_float_u128_shift_u64(upper_mantissa, upper_shift)
        );
    }

    proven_float_bigint_set_u128_parts(midpoint_num, sum);
    *mid_exp2 = min_exp2 - 1;
    return true;
}

typedef struct {
    proven_i64 exp10;
    bool pow5_factor_ready;
    proven_float_bigint_t pow5_factor;
    proven_float_bigint_t scaled_significand;
    bool scaled_significand_ready;
} proven_float_exact_compare_state_t;

typedef struct {
    proven_i64 exp10;
    bool pow5_factor_ready;
    proven_float_bigint_t pow5_factor;
} proven_float_eisel_validate_state_t;

static bool proven_float_prepare_exact_compare_state(const proven_float_decimal_number_t *decimal,
                                                     proven_float_exact_compare_state_t *state) {
    if (!decimal || !state) {
        return false;
    }

    state->exp10 = decimal->exp10;
    state->pow5_factor_ready = false;
    state->pow5_factor.limbs[0] = 1u;
    state->pow5_factor.len = 1u;
    state->scaled_significand_ready = false;

    if (decimal->exp10 == 0) {
        state->pow5_factor_ready = true;
    } else if (proven_float_bigint_build_pow5_cached(decimal->exp10 < 0 ? -decimal->exp10 : decimal->exp10, &state->pow5_factor)) {
        state->pow5_factor_ready = true;
    }
    if (decimal->exp10 > 0) {
        proven_float_bigint_copy(&state->scaled_significand, &decimal->significand);
        if (state->pow5_factor_ready && proven_float_bigint_mul_factor(&state->scaled_significand, &state->pow5_factor)) {
            state->scaled_significand_ready = true;
        }
    }

    return true;
}

#if !PROVEN_FLOAT_DECIMAL_SMALL
[[maybe_unused]]
static bool proven_float_prepare_eisel_validate_state(const proven_float_decimal_number_t *decimal,
                                                      proven_float_eisel_validate_state_t *state) {
    if (!decimal || !state) {
        return false;
    }

    state->exp10 = decimal->exp10;
    state->pow5_factor_ready = false;
    state->pow5_factor.limbs[0] = 1u;
    state->pow5_factor.len = 1u;

    if (decimal->exp10 == 0) {
        state->pow5_factor_ready = true;
        return true;
    }

    if (proven_float_bigint_build_pow5_cached(decimal->exp10 < 0 ? -decimal->exp10 : decimal->exp10, &state->pow5_factor)) {
        state->pow5_factor_ready = true;
    }

    return true;
}

static int proven_float_compare_mantissa_to_scaled_legacy(const proven_float_decimal_number_t *decimal,
                                                          const proven_float_bigint_t *rhs_int, proven_i64 rhs_exp2) {
    proven_float_bigint_t lhs_int;
    proven_float_bigint_t rhs_work;
    proven_float_bigint_t pow5_factor;
    proven_i64 lhs_exp2 = 0;
    bool rhs_work_ready = false;

    if (!decimal || !rhs_int) {
        return -1;
    }

    proven_float_bigint_set_u64(&lhs_int, decimal->mantissa_u64);

    if (decimal->exp10 >= 0) {
        if (!proven_float_bigint_build_pow5_cached(decimal->exp10, &pow5_factor)) {
            return 1;
        }
        if (!proven_float_bigint_mul_factor(&lhs_int, &pow5_factor)) {
            return 1;
        }
        lhs_exp2 = decimal->exp10;
    } else {
        proven_i64 neg_exp10 = -decimal->exp10;
        if (!proven_float_bigint_build_pow5_cached(neg_exp10, &pow5_factor)) {
            return -1;
        }
        rhs_work_ready = true;
        proven_float_bigint_copy(&rhs_work, rhs_int);
        if (!proven_float_bigint_mul_factor(&rhs_work, &pow5_factor)) {
            return -1;
        }
        rhs_exp2 += neg_exp10;
    }

    if (lhs_exp2 > rhs_exp2) {
        if (!proven_float_bigint_shl_bits(&lhs_int, lhs_exp2 - rhs_exp2)) {
            return 1;
        }
    } else if (rhs_exp2 > lhs_exp2) {
        if (!rhs_work_ready) {
            proven_float_bigint_copy(&rhs_work, rhs_int);
            rhs_work_ready = true;
        }
        if (!proven_float_bigint_shl_bits(&rhs_work, rhs_exp2 - lhs_exp2)) {
            return -1;
        }
    }

    if (rhs_work_ready) {
        return proven_float_bigint_cmp(&lhs_int, &rhs_work);
    }
    return proven_float_bigint_cmp(&lhs_int, rhs_int);
}

static int proven_float_compare_mantissa_to_scaled_with_state(const proven_float_decimal_number_t *decimal,
                                                              const proven_float_eisel_validate_state_t *state,
                                                              const proven_float_bigint_t *rhs_int, proven_i64 rhs_exp2) {
    if (!decimal || !state || !rhs_int) {
        return -1;
    }

    if (decimal->exp10 > 0) {
        proven_float_bigint_t lhs_int;
        proven_float_bigint_set_u64(&lhs_int, decimal->mantissa_u64);
        if (state->pow5_factor_ready) {
            if (!proven_float_bigint_mul_factor(&lhs_int, &state->pow5_factor)) {
                return proven_float_compare_mantissa_to_scaled_legacy(decimal, rhs_int, rhs_exp2);
            }
            return proven_float_compare_bigints_with_exp2(&lhs_int, decimal->exp10, rhs_int, rhs_exp2);
        }
        return proven_float_compare_mantissa_to_scaled_legacy(decimal, rhs_int, rhs_exp2);
    }

    if (decimal->exp10 < 0) {
        if (!state->pow5_factor_ready) {
            return proven_float_compare_mantissa_to_scaled_legacy(decimal, rhs_int, rhs_exp2);
        }
        proven_float_bigint_t lhs_int;
        proven_float_bigint_set_u64(&lhs_int, decimal->mantissa_u64);
        proven_float_bigint_t rhs_work;
        if (rhs_int->len == 1u) {
            if (!proven_float_bigint_mul_u64_factor(&rhs_work, rhs_int->limbs[0], &state->pow5_factor)) {
                return proven_float_compare_mantissa_to_scaled_legacy(decimal, rhs_int, rhs_exp2);
            }
        } else {
            proven_float_bigint_copy(&rhs_work, rhs_int);
            if (!proven_float_bigint_mul_factor(&rhs_work, &state->pow5_factor)) {
                return proven_float_compare_mantissa_to_scaled_legacy(decimal, rhs_int, rhs_exp2);
            }
        }
        return proven_float_compare_bigints_with_exp2(&lhs_int, 0, &rhs_work, rhs_exp2 - decimal->exp10);
    }

    {
        proven_float_bigint_t lhs_int;
        proven_float_bigint_set_u64(&lhs_int, decimal->mantissa_u64);
        return proven_float_compare_bigints_with_exp2(&lhs_int, 0, rhs_int, rhs_exp2);
    }
}

static int proven_float_compare_mantissa_to_bits(const proven_float_decimal_number_t *decimal,
                                                 const proven_float_eisel_validate_state_t *state,
                                                 proven_u64 bits) {
    proven_u64 mantissa = 0;
    proven_i64 exp2 = 0;
    proven_float_bigint_t rhs_int;

    proven_float_f64_to_scaled(bits, &mantissa, &exp2);
    proven_float_bigint_set_u64(&rhs_int, mantissa);
    return proven_float_compare_mantissa_to_scaled_with_state(decimal, state, &rhs_int, exp2);
}

static int proven_float_compare_mantissa_to_midpoint(const proven_float_decimal_number_t *decimal,
                                                     const proven_float_eisel_validate_state_t *state,
                                                     proven_u64 lower_bits, proven_u64 upper_bits) {
    proven_u64 lower_mantissa = 0;
    proven_u64 upper_mantissa = 0;
    proven_i64 lower_exp2 = 0;
    proven_i64 upper_exp2 = 0;
    proven_float_bigint_t midpoint_num;

    // The midpoint has at most two limbs, and the copy below reads only those. GCC 16 at -O3
    // cannot see the bound through the copy's unrolled cases and warns that limbs 2 and 3 may
    // be read uninitialised; two stores are cheaper than clearing the whole array.
    midpoint_num.limbs[2] = 0u;
    midpoint_num.limbs[3] = 0u;
    proven_float_f64_to_scaled(lower_bits, &lower_mantissa, &lower_exp2);
    proven_float_f64_to_scaled(upper_bits, &upper_mantissa, &upper_exp2);
    if (!proven_float_bigint_from_adjacent_midpoint(lower_mantissa, lower_exp2, upper_mantissa, upper_exp2, &midpoint_num, &lower_exp2)) {
        return -1;
    }

    return proven_float_compare_mantissa_to_scaled_with_state(decimal, state, &midpoint_num, lower_exp2);
}
#endif /* !PROVEN_FLOAT_DECIMAL_SMALL */

static int proven_float_compare_decimal_to_scaled_legacy(const proven_float_decimal_number_t *decimal,
                                                         const proven_float_bigint_t *rhs_int, proven_i64 rhs_exp2) {
    proven_float_bigint_t lhs_int;
    proven_float_bigint_t rhs_work;
    proven_i64 lhs_exp2 = 0;
    bool rhs_work_ready = false;

    proven_float_bigint_copy(&lhs_int, &decimal->significand);

    if (decimal->exp10 >= 0) {
        if (!proven_float_bigint_mul_pow5(&lhs_int, decimal->exp10)) {
            return 1;
        }
        lhs_exp2 = decimal->exp10;
    } else {
        proven_i64 neg_exp10 = -decimal->exp10;
        proven_float_bigint_copy(&rhs_work, rhs_int);
        rhs_work_ready = true;
        if (!proven_float_bigint_mul_pow5(&rhs_work, neg_exp10)) {
            return -1;
        }
        rhs_exp2 += neg_exp10;
    }

    if (lhs_exp2 > rhs_exp2) {
        if (!proven_float_bigint_shl_bits(&lhs_int, lhs_exp2 - rhs_exp2)) {
            return 1;
        }
    } else if (rhs_exp2 > lhs_exp2) {
        if (!rhs_work_ready) {
            proven_float_bigint_copy(&rhs_work, rhs_int);
            rhs_work_ready = true;
        }
        if (!proven_float_bigint_shl_bits(&rhs_work, rhs_exp2 - lhs_exp2)) {
            return -1;
        }
    }

    if (rhs_work_ready) {
        return proven_float_bigint_cmp(&lhs_int, &rhs_work);
    }
    return proven_float_bigint_cmp(&lhs_int, rhs_int);
}

static int proven_float_compare_decimal_to_scaled_raw(const proven_float_decimal_number_t *decimal,
                                                      const proven_float_exact_compare_state_t *state,
                                                      const proven_float_bigint_t *rhs_int, proven_i64 rhs_exp2) {
    if (!decimal || !state || !rhs_int) {
        return -1;
    }

    if (decimal->exp10 > 0) {
        if (state->pow5_factor_ready && state->scaled_significand_ready) {
            return proven_float_compare_bigints_with_exp2(&state->scaled_significand, decimal->exp10, rhs_int, rhs_exp2);
        }
        return proven_float_compare_decimal_to_scaled_legacy(decimal, rhs_int, rhs_exp2);
    }

    if (decimal->exp10 < 0) {
        if (!state->pow5_factor_ready) {
            return proven_float_compare_decimal_to_scaled_legacy(decimal, rhs_int, rhs_exp2);
        }
        proven_float_bigint_t rhs_work;
        if (rhs_int->len == 1u) {
            if (!proven_float_bigint_mul_u64_factor(&rhs_work, rhs_int->limbs[0], &state->pow5_factor)) {
                return proven_float_compare_decimal_to_scaled_legacy(decimal, rhs_int, rhs_exp2);
            }
        } else {
            if (!proven_float_bigint_copy_mul_factor(&rhs_work, rhs_int, &state->pow5_factor)) {
                return proven_float_compare_decimal_to_scaled_legacy(decimal, rhs_int, rhs_exp2);
            }
        }
        return proven_float_compare_bigints_with_exp2(&decimal->significand, 0, &rhs_work, rhs_exp2 - decimal->exp10);
    }

    return proven_float_compare_bigints_with_exp2(&decimal->significand, 0, rhs_int, rhs_exp2);
}

/*
 * Sticky-aware comparison of the decimal value against a scaled candidate.
 * The stored significand may be a truncation of a longer input; when it compares
 * exactly equal to the candidate but dropped digits were nonzero, the true value
 * is strictly greater, so the tie is broken upward. With the significand cap at
 * least as large as the longest binary64 rounding boundary, an exact-equal raw
 * result implies the candidate has no digits past the kept prefix, so this tie
 * break is exact.
 */
static int proven_float_compare_decimal_to_scaled(const proven_float_decimal_number_t *decimal,
                                                  const proven_float_exact_compare_state_t *state,
                                                  const proven_float_bigint_t *rhs_int, proven_i64 rhs_exp2) {
    int raw = proven_float_compare_decimal_to_scaled_raw(decimal, state, rhs_int, rhs_exp2);
    if (raw == 0 && decimal && decimal->significand_sticky) {
        return 1;
    }
    return raw;
}

static int proven_float_compare_decimal_to_bits(const proven_float_decimal_number_t *decimal,
                                                const proven_float_exact_compare_state_t *state,
                                                proven_u64 bits) {
    proven_u64 mantissa = 0;
    proven_i64 exp2 = 0;
    proven_float_bigint_t rhs_int;

    proven_float_f64_to_scaled(bits, &mantissa, &exp2);
    proven_float_bigint_set_u64(&rhs_int, mantissa);
    return proven_float_compare_decimal_to_scaled(decimal, state, &rhs_int, exp2);
}

static int proven_float_compare_decimal_to_midpoint(const proven_float_decimal_number_t *decimal,
                                                    const proven_float_exact_compare_state_t *state,
                                                    proven_u64 lower_bits, proven_u64 upper_bits) {
    proven_u64 lower_mantissa = 0;
    proven_u64 upper_mantissa = 0;
    proven_i64 lower_exp2 = 0;
    proven_i64 upper_exp2 = 0;
    proven_float_bigint_t midpoint_num;

    // The midpoint has at most two limbs, and the copy below reads only those. GCC 16 at -O3
    // cannot see the bound through the copy's unrolled cases and warns that limbs 2 and 3 may
    // be read uninitialised; two stores are cheaper than clearing the whole array.
    midpoint_num.limbs[2] = 0u;
    midpoint_num.limbs[3] = 0u;
    proven_float_f64_to_scaled(lower_bits, &lower_mantissa, &lower_exp2);
    proven_float_f64_to_scaled(upper_bits, &upper_mantissa, &upper_exp2);
    if (!proven_float_bigint_from_adjacent_midpoint(lower_mantissa, lower_exp2, upper_mantissa, upper_exp2, &midpoint_num, &lower_exp2)) {
        return -1;
    }

    return proven_float_compare_decimal_to_scaled(decimal, state, &midpoint_num, lower_exp2);
}

#if !PROVEN_FLOAT_DECIMAL_SMALL
[[maybe_unused]]
static proven_float_fast_path_result_t proven_float_validate_eisel_lemire_candidate(
    const proven_float_decimal_number_t *decimal,
    const proven_float_eisel_validate_state_t *state,
    proven_u64 candidate_bits,
    proven_u64 *bits_out
) {
    const proven_u64 max_finite_bits = 0x7fefffffffffffffull;
    int cmp = 0;
    int cmp_mid = 0;

    if (decimal == 0 || bits_out == 0 || state == 0) {
        return PROVEN_FLOAT_FAST_PATH_UNSUPPORTED;
    }

    cmp = proven_float_compare_mantissa_to_bits(decimal, state, candidate_bits);
    if (cmp == 0) {
        *bits_out = candidate_bits;
        return PROVEN_FLOAT_FAST_PATH_SUCCESS;
    }

    if (cmp < 0) {
        if (candidate_bits == 0u) {
            return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
        }
        cmp_mid = proven_float_compare_mantissa_to_midpoint(decimal, state, candidate_bits - 1u, candidate_bits);
        if (cmp_mid > 0 || (cmp_mid == 0 && (candidate_bits & 1ull) == 0u)) {
            *bits_out = candidate_bits;
            return PROVEN_FLOAT_FAST_PATH_SUCCESS;
        }
        return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
    }

    if (candidate_bits == max_finite_bits) {
        return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
    }

    cmp_mid = proven_float_compare_mantissa_to_midpoint(decimal, state, candidate_bits, candidate_bits + 1u);
    if (cmp_mid < 0 || (cmp_mid == 0 && (candidate_bits & 1ull) == 0u)) {
        *bits_out = candidate_bits;
        return PROVEN_FLOAT_FAST_PATH_SUCCESS;
    }
    return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
}
#endif /* !PROVEN_FLOAT_DECIMAL_SMALL */

/* Defined unconditionally: it needs no 128-bit integers and is used by both the
 * Eisel-Lemire fast path and the estimate path (which is always compiled). */
static proven_float_fast_path_result_t proven_float_pack_binary64_candidate(
    proven_u64 sig,
    proven_i64 unbiased_exp,
    proven_u64 *bits_out
) {
    proven_u64 frac = 0;
    proven_i64 shift = 0;

    if (bits_out == 0) {
        return PROVEN_FLOAT_FAST_PATH_UNSUPPORTED;
    }
    if (sig < (1ull << 52) || sig >= (1ull << 53)) {
        return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
    }
    if (unbiased_exp > 1023) {
        return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
    }

    if (unbiased_exp >= -1022) {
        *bits_out = ((proven_u64)(unbiased_exp + 1023) << 52) | (sig & 0x000fffffffffffffull);
        return PROVEN_FLOAT_FAST_PATH_SUCCESS;
    }

    shift = -1022 - unbiased_exp;
    if (shift >= 64) {
        *bits_out = 0u;
        return PROVEN_FLOAT_FAST_PATH_SUCCESS;
    }

    frac = sig >> (unsigned)shift;
    if (shift > 0) {
        proven_u64 mask = (1ull << (unsigned)shift) - 1ull;
        proven_u64 rem = sig & mask;
        proven_u64 halfway = 1ull << (unsigned)(shift - 1);
        if (rem > halfway || (rem == halfway && (frac & 1ull) != 0u)) {
            ++frac;
        }
    }

    if (frac >= (1ull << 52)) {
        *bits_out = 0x0010000000000000ull;
        return PROVEN_FLOAT_FAST_PATH_SUCCESS;
    }

    *bits_out = frac;
    return PROVEN_FLOAT_FAST_PATH_SUCCESS;
}

#if !PROVEN_FLOAT_DECIMAL_SMALL
[[maybe_unused]]
static proven_float_fast_path_result_t proven_float_finalize_eisel_lemire_candidate_bits(
    const proven_float_decimal_number_t *decimal,
    const proven_float_eisel_validate_state_t *state,
    proven_u64 candidate_bits,
    proven_u64 *bits_out
) {
    proven_u64 exp_bits = (candidate_bits >> 52) & 0x7ffull;

    if (decimal == 0 || bits_out == 0) {
        return PROVEN_FLOAT_FAST_PATH_UNSUPPORTED;
    }
    if (candidate_bits == 0u || exp_bits == 0x7ffull) {
        return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
    }

    return proven_float_validate_eisel_lemire_candidate(decimal, state, candidate_bits, bits_out);
}

[[maybe_unused]]
static proven_float_fast_path_result_t proven_float_finalize_eisel_lemire_significand(
    const proven_float_decimal_number_t *decimal,
    const proven_float_eisel_validate_state_t *state,
    proven_u64 sig,
    proven_i64 unbiased_exp,
    proven_u64 *bits_out
) {
    proven_u64 candidate_bits = 0;

    if (proven_float_pack_binary64_candidate(sig, unbiased_exp, &candidate_bits) != PROVEN_FLOAT_FAST_PATH_SUCCESS) {
        return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
    }

    return proven_float_finalize_eisel_lemire_candidate_bits(decimal, state, candidate_bits, bits_out);
}
#endif /* !PROVEN_FLOAT_DECIMAL_SMALL */

static proven_err_t proven_float_try_clinger(const proven_float_decimal_number_t *decimal, double *out) {
    static const double pow10_exact[] = {
        1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
        1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22,
    };

    if (!decimal->mantissa_fits_u64 || decimal->mantissa_u64 > 9007199254740991ull) {
        return PROVEN_ERR_UNSUPPORTED;
    }
    if (decimal->exp10 < -22 || decimal->exp10 > 22) {
        return PROVEN_ERR_UNSUPPORTED;
    }

    if (decimal->exp10 >= 0) {
        *out = (double)decimal->mantissa_u64 * pow10_exact[(proven_size_t)decimal->exp10];
    } else {
        *out = (double)decimal->mantissa_u64 / pow10_exact[(proven_size_t)(-decimal->exp10)];
    }
    if (decimal->negative) {
        *out = -*out;
    }
    return PROVEN_OK;
}

#if !PROVEN_FLOAT_DECIMAL_SMALL
typedef struct proven_u256_parts_t {
    proven_u64 limb0;
    proven_u64 limb1;
    proven_u64 limb2;
    proven_u64 limb3;
} proven_u256_parts_t;

static proven_u256_parts_t proven_float_mul_u64_u128_to_u256(proven_u64 lhs, proven_u128_parts_t rhs) {
    proven_u128_parts_t lo_prod = proven_float_mul_u64_u64_to_u128(lhs, rhs.lo);
    proven_u128_parts_t hi_prod = proven_float_mul_u64_u64_to_u128(lhs, rhs.hi);
    proven_u64 limb1 = lo_prod.hi + hi_prod.lo;
    proven_u64 carry = limb1 < lo_prod.hi ? 1ull : 0ull;
    return (proven_u256_parts_t){
        .limb0 = lo_prod.lo,
        .limb1 = limb1,
        .limb2 = hi_prod.hi + carry,
        .limb3 = 0u,
    };
}

static int proven_float_u256_bit_length(proven_u256_parts_t value) {
    if (value.limb3 != 0u) {
        return 256 - proven_float_clz_u64(value.limb3);
    }
    if (value.limb2 != 0u) {
        return 192 - proven_float_clz_u64(value.limb2);
    }
    if (value.limb1 != 0u) {
        return 128 - proven_float_clz_u64(value.limb1);
    }
    if (value.limb0 != 0u) {
        return 64 - proven_float_clz_u64(value.limb0);
    }
    return 0;
}

static proven_u64 proven_float_u256_shr_to_u64(proven_u256_parts_t value, unsigned shift, bool *sticky) {
    /* An array of its own: indexing past `limb0` would leave that member (undefined behaviour,
     * whatever the struct's layout). */
    const proven_u64 limbs[4] = { value.limb0, value.limb1, value.limb2, value.limb3 };
    proven_u64 result = 0;
    bool extra = false;
    unsigned limb = shift / 64u;
    unsigned bits = shift % 64u;

    if (shift >= 256u) {
        extra = value.limb0 != 0u || value.limb1 != 0u || value.limb2 != 0u || value.limb3 != 0u;
        result = 0u;
    } else {
        result = limbs[limb] >> bits;
        if (bits != 0u && limb + 1u < 4u) {
            result |= limbs[limb + 1u] << (64u - bits);
        }
        for (unsigned i = 0; i < limb; ++i) {
            extra = extra || limbs[i] != 0u;
        }
        if (bits != 0u) {
            proven_u64 mask = (1ull << bits) - 1ull;
            extra = extra || (limbs[limb] & mask) != 0u;
        }
    }

    if (sticky) {
        *sticky = extra;
    }
    return result;
}

static proven_float_fast_path_result_t proven_float_round_u256_to_significand(
    proven_u256_parts_t integer,
    proven_i64 exp2,
    proven_u64 *sig_out,
    proven_i64 *unbiased_exp_out
) {
    int bit_length = proven_float_u256_bit_length(integer);
    int shift = bit_length - 53;
    proven_u64 significand = 0;
    bool sticky = false;
    proven_i64 unbiased_exp = exp2 + (proven_i64)bit_length - 1;

    if (bit_length == 0 || sig_out == 0 || unbiased_exp_out == 0) {
        return PROVEN_FLOAT_FAST_PATH_UNSUPPORTED;
    }

    if (shift <= 0) {
        significand = integer.limb0 << (unsigned)(-shift);
    } else {
        proven_u64 truncated = proven_float_u256_shr_to_u64(integer, (unsigned)shift, NULL);
        bool round_bit = false;
        if ((unsigned)(shift - 1) < 256u) {
            round_bit = (proven_float_u256_shr_to_u64(integer, (unsigned)(shift - 1), NULL) & 1ull) != 0u;
        }
        if (shift > 1) {
            (void)proven_float_u256_shr_to_u64(integer, (unsigned)(shift - 1), &sticky);
        }
        significand = truncated;
        if (round_bit && (sticky || (significand & 1ull) != 0u)) {
            ++significand;
            if (significand == (1ull << 53)) {
                significand >>= 1;
                ++unbiased_exp;
            }
        }
    }

    *sig_out = significand;
    *unbiased_exp_out = unbiased_exp;
    return PROVEN_FLOAT_FAST_PATH_SUCCESS;
}

static proven_float_fast_path_result_t proven_float_try_eisel_lemire_product_u256(
    const proven_float_decimal_number_t *decimal,
    const proven_float_eisel_validate_state_t *state,
    proven_u256_parts_t product,
    proven_i64 exp2,
    proven_u64 *bits_out
) {
    proven_u64 sig = 0;
    proven_i64 unbiased_exp = 0;

    if (proven_float_round_u256_to_significand(product, exp2, &sig, &unbiased_exp) != PROVEN_FLOAT_FAST_PATH_SUCCESS) {
        return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
    }

    return proven_float_finalize_eisel_lemire_significand(decimal, state, sig, unbiased_exp, bits_out);
}

static proven_float_fast_path_result_t proven_float_try_eisel_lemire_cached_power_product(
    const proven_float_decimal_number_t *decimal,
    const proven_float_eisel_validate_state_t *state,
    proven_u64 integer,
    proven_u128_parts_t cached_power,
    proven_i64 exp2,
    proven_u64 *bits_out
) {
    proven_u256_parts_t product;

    if (decimal == 0 || integer == 0u || bits_out == 0) {
        return PROVEN_FLOAT_FAST_PATH_UNSUPPORTED;
    }

    product = proven_float_mul_u64_u128_to_u256(integer, cached_power);
    return proven_float_try_eisel_lemire_product_u256(decimal, state, product, exp2, bits_out);
}

static bool proven_float_build_cached_power_product_plan(
    proven_i64 exp10,
    proven_float_eisel_lemire_candidate_plan_t *plan
) {
    if (plan == 0) {
        return false;
    }
    if (exp10 >= 0) {
        proven_size_t q = (proven_size_t)exp10;
        if (q <= PROVEN_FLOAT_CACHED_POW5_U128_MAX_Q) {
            proven_float_cached_pow5_u128_entry_t entry = proven_float_cached_pow5_u128[q];
            *plan = (proven_float_eisel_lemire_candidate_plan_t){
                .mode = PROVEN_FLOAT_EISEL_LEMIRE_CANDIDATE_PRODUCT,
                .wide = { .lo = entry.lo, .hi = entry.hi },
                .exp2 = (proven_i64)q,
            };
            return true;
        } else if (q <= PROVEN_FLOAT_CACHED_POW5_SCALED_U128_MAX_Q) {
            proven_float_cached_pow5_scaled_u128_entry_t entry = proven_float_cached_pow5_scaled_u128[q];
            *plan = (proven_float_eisel_lemire_candidate_plan_t){
                .mode = PROVEN_FLOAT_EISEL_LEMIRE_CANDIDATE_PRODUCT,
                .wide = { .lo = entry.lo, .hi = entry.hi },
                .exp2 = (proven_i64)q + (proven_i64)entry.shift,
            };
            return true;
        }
        return false;
    }

    {
        proven_size_t q = (proven_size_t)(-exp10);
        if (q > PROVEN_FLOAT_CACHED_POW5_INV_U128_MAX_Q) {
            return false;
        }
        proven_float_cached_pow5_inv_u128_entry_t entry = proven_float_cached_pow5_inv_u128[q];
        *plan = (proven_float_eisel_lemire_candidate_plan_t){
            .mode = PROVEN_FLOAT_EISEL_LEMIRE_CANDIDATE_PRODUCT,
            .wide = { .lo = entry.lo, .hi = entry.hi },
            .exp2 = -((proven_i64)entry.shift) - (proven_i64)q,
        };
        return true;
    }
}

static proven_float_fast_path_result_t proven_float_execute_eisel_lemire_plan(
    const proven_float_decimal_number_t *decimal,
    const proven_float_eisel_validate_state_t *state,
    const proven_float_eisel_lemire_candidate_plan_t *plan,
    proven_u64 *bits_out,
    proven_float_decimal_stats_t *stats
) {
    if (decimal == 0 || plan == 0 || bits_out == 0) {
        return PROVEN_FLOAT_FAST_PATH_UNSUPPORTED;
    }

    switch (plan->mode) {
        case PROVEN_FLOAT_EISEL_LEMIRE_CANDIDATE_PRODUCT: {
            proven_float_fast_path_result_t result = proven_float_try_eisel_lemire_cached_power_product(
                decimal,
                state,
                decimal->mantissa_u64,
                plan->wide,
                plan->exp2,
                bits_out
            );
            if (result == PROVEN_FLOAT_FAST_PATH_SUCCESS && stats != 0) {
                ++stats->eisel_lemire_product_plan_hits;
            }
            return result;
        }
    }

    return PROVEN_FLOAT_FAST_PATH_UNSUPPORTED;
}

static proven_float_fast_path_result_t proven_float_try_eisel_lemire_pow5_product_q(
    const proven_float_decimal_number_t *decimal,
    const proven_float_eisel_validate_state_t *state,
    proven_size_t q,
    proven_u64 *bits_out,
    proven_float_decimal_stats_t *stats
) {
    proven_float_eisel_lemire_candidate_plan_t plan;

    if (decimal == 0 || bits_out == 0) {
        return PROVEN_FLOAT_FAST_PATH_UNSUPPORTED;
    }
    if (!proven_float_build_cached_power_product_plan((proven_i64)q, &plan)) {
        return PROVEN_FLOAT_FAST_PATH_UNSUPPORTED;
    }

    return proven_float_execute_eisel_lemire_plan(decimal, state, &plan, bits_out, stats);
}

static proven_float_fast_path_result_t proven_float_try_eisel_lemire_negative_q(
    const proven_float_decimal_number_t *decimal,
    const proven_float_eisel_validate_state_t *state,
    proven_size_t q,
    proven_u64 *bits_out,
    proven_float_decimal_stats_t *stats
) {
    proven_float_eisel_lemire_candidate_plan_t plan;

    if (decimal == 0 || bits_out == 0) {
        return PROVEN_FLOAT_FAST_PATH_UNSUPPORTED;
    }

    if (proven_float_build_cached_power_product_plan(-(proven_i64)q, &plan)) {
        return proven_float_execute_eisel_lemire_plan(decimal, state, &plan, bits_out, stats);
    }
    return PROVEN_FLOAT_FAST_PATH_UNSUPPORTED;
}


static proven_float_fast_path_result_t proven_float_try_eisel_lemire_with_state(
    const proven_float_decimal_number_t *decimal,
    const proven_float_eisel_validate_state_t *state,
    proven_u64 *bits_out,
    proven_float_decimal_stats_t *stats
) {
    /*
     * RFC-0001 target: this layer grows into a full Eisel-Lemire candidate path.
     * Current subset:
     * - requires a 64-bit significand
     * - routes both positive and negative decimal exponents through one
     *   signed cached-power product plan builder
     * - returns UNCERTAIN instead of guessing outside the checked subset
     */
    if (!decimal->mantissa_fits_u64 || decimal->significant_digits > 19u) {
        return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
    }
    if (decimal->exp10 > (proven_i64)PROVEN_FLOAT_CACHED_POW5_SCALED_U128_MAX_Q ||
        decimal->exp10 < -(proven_i64)PROVEN_FLOAT_CACHED_POW5_INV_U128_MAX_Q) {
        return PROVEN_FLOAT_FAST_PATH_UNSUPPORTED;
    }
    if (bits_out == 0) {
        return PROVEN_FLOAT_FAST_PATH_UNSUPPORTED;
    }

    if (decimal->exp10 > 0) {
        return proven_float_try_eisel_lemire_pow5_product_q(
            decimal, state, (proven_size_t)decimal->exp10, bits_out, stats);
    }

    if (decimal->exp10 < 0) {
        proven_size_t q = (proven_size_t)(-decimal->exp10);
        return proven_float_try_eisel_lemire_negative_q(decimal, state, q, bits_out, stats);
    }

    if (decimal->exp10 == 0) {
        return proven_float_try_eisel_lemire_pow5_product_q(decimal, state, 0u, bits_out, stats);
    }

    return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
}

static proven_float_fast_path_result_t proven_float_try_eisel_lemire(const proven_float_decimal_number_t *decimal,
                                                                     proven_u64 *bits_out,
                                                                     proven_float_decimal_stats_t *stats) {
    proven_float_eisel_validate_state_t state;

    if (!proven_float_prepare_eisel_validate_state(decimal, &state)) {
        return PROVEN_FLOAT_FAST_PATH_UNSUPPORTED;
    }

    return proven_float_try_eisel_lemire_with_state(decimal, &state, bits_out, stats);
}
#endif /* !PROVEN_FLOAT_DECIMAL_SMALL */

/*
 * Pull a normal positive double back into [0.5, 1) and fold the binary exponent
 * it carried into *exp_acc. This is a freestanding-safe frexp specialised for
 * the always-normal, always-positive intermediates of the estimate path; it
 * works purely on the bit pattern so the PAL math boundary is preserved.
 */
static double proven_float_frexp_normal(double x, proven_i64 *exp_acc) {
    proven_u64 bits = proven_float_bits_f64(x);
    proven_u64 exp_field = (bits >> 52) & 0x7ffull;

    *exp_acc += (proven_i64)exp_field - 1022;
    bits = (bits & ~(0x7ffull << 52)) | (1022ull << 52);
    return proven_float_from_bits(bits);
}

/*
 * Best-effort estimate of the magnitude bits for a decimal that has reached the
 * exact fallback. The value is significand x 10^exp10; this reconstructs it as a
 * normalised double mantissa times a power of two, multiplies in 5^exp10 with
 * exact chunked powers and bit-level renormalisation (so no intermediate over-
 * or underflows), then packs the result with the shared candidate packer.
 *
 * Returns false when no usable estimate is available so the caller falls back to
 * the full exponent-bracket search. The estimate is only a seed: the exact
 * binary search verifies a window around it before trusting it, so a few ULP of
 * error here only affects speed, never the rounded result.
 */
static bool proven_float_estimate_value_bits(const proven_float_decimal_number_t *decimal, proven_u64 *bits_out) {
    /* 5^0 .. 5^22, all exactly representable in binary64 (5^22 < 2^53). */
    static const double pow5_exact[] = {
        1.0, 5.0, 25.0, 125.0, 625.0, 3125.0, 15625.0, 78125.0, 390625.0,
        1953125.0, 9765625.0, 48828125.0, 244140625.0, 1220703125.0,
        6103515625.0, 30517578125.0, 152587890625.0, 762939453125.0,
        3814697265625.0, 19073486328125.0, 95367431640625.0,
        476837158203125.0, 2384185791015625.0,
    };
    const double pow5_chunk = 2384185791015625.0; /* 5^22 */
    const proven_float_bigint_t *sig = &decimal->significand;
    proven_i64 acc2;
    proven_i64 nbits;
    proven_u64 top;
    proven_u64 hi_limb;
    proven_u64 mant_sig;
    double md;
    proven_size_t n;
    int lz;

    if (bits_out == 0 || sig->len == 0u) {
        return false;
    }

    /* Reconstruct the significand as top x 2^(nbits-64), top in [2^63, 2^64). */
    n = sig->len;
    hi_limb = sig->limbs[n - 1u];
    lz = proven_float_clz_u64(hi_limb);
    nbits = (proven_i64)(n - 1u) * 64 + (64 - lz);
    if (lz == 0) {
        top = hi_limb;
    } else {
        proven_u64 lo_limb = (n >= 2u) ? sig->limbs[n - 2u] : 0u;
        top = (hi_limb << lz) | (lo_limb >> (64 - lz));
    }

    acc2 = nbits - 64;
    md = proven_float_frexp_normal((double)top, &acc2);

    /* Multiply in 5^exp10 using exact chunks, renormalising md each step. */
    if (decimal->exp10 >= 0) {
        proven_i64 e = decimal->exp10;
        while (e >= 22) {
            md = proven_float_frexp_normal(md * pow5_chunk, &acc2);
            e -= 22;
        }
        if (e > 0) {
            md = proven_float_frexp_normal(md * pow5_exact[(proven_size_t)e], &acc2);
        }
    } else {
        proven_i64 e = -decimal->exp10;
        while (e >= 22) {
            md = proven_float_frexp_normal(md / pow5_chunk, &acc2);
            e -= 22;
        }
        if (e > 0) {
            md = proven_float_frexp_normal(md / pow5_exact[(proven_size_t)e], &acc2);
        }
    }

    /* Fold in the 2^exp10 factor: value ~= md x 2^(acc2 + exp10), md in [0.5,1). */
    acc2 += decimal->exp10;

    /* md in [0.5,1) packs as significand (1<<52)|frac with unbiased exp acc2-1. */
    mant_sig = (1ull << 52) | (proven_float_bits_f64(md) & 0x000fffffffffffffull);
    if (proven_float_pack_binary64_candidate(mant_sig, acc2 - 1, bits_out) != PROVEN_FLOAT_FAST_PATH_SUCCESS) {
        return false;
    }
    return true;
}

#if !PROVEN_FLOAT_DECIMAL_SMALL
/*
 * Direct Eisel-Lemire: the decimal w * 10^q (w exact, at most 19 digits) as one 64x128-bit
 * product with a truncated 128-bit 5^q, and a certainty test on the product's low bits instead
 * of an exact big-integer comparison. After Lemire, "Number Parsing at a Gigabyte per Second"
 * (Software: Practice and Experience, 2021), in its conservative form: whenever the truncated
 * product could round differently from the exact one - its low bits all ones, a possible tie,
 * a subnormal or an overflowing result - it answers UNCERTAIN and the staged, exactly-validated
 * layer below decides. So it only ever returns a result it has proved.
 *
 * Why it exists: the staged layer validates every candidate with big-integer arithmetic, which
 * made a 17-digit parse cost ~200 ns; this answers most of them from two multiplications.
 */
static proven_float_fast_path_result_t proven_float_eisel_lemire_core(proven_u64 w, proven_i64 q, proven_u64 *bits_out) {
    if (w == 0u || q < PROVEN_FLOAT_EL_POW5_MIN_Q || q > PROVEN_FLOAT_EL_POW5_MAX_Q) {
        return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
    }

    int lz = proven_float_clz_u64(w);
    w <<= (unsigned)lz;

    /* floor(q * log2(10)), exact over the table's range (checked by the table generator);
     * written as a floor division so it does not rely on >> of a negative number. */
    const proven_i64 t = 217706 * q;
    const proven_i64 floor_log2_pow10 = t >= 0 ? (t >> 16) : -((-t + 65535) >> 16);
    const proven_i64 exponent = floor_log2_pow10 + 1024 + 63;

    const proven_float_cached_pow5_u128_entry_t *f = &proven_float_el_pow5_128[q - PROVEN_FLOAT_EL_POW5_MIN_Q];
    proven_u128_parts_t product = proven_float_mul_u64_u64_to_u128(w, f->hi);
    proven_u64 lower = product.lo;
    proven_u64 upper = product.hi;

    /* The top 55 bits of `upper` are exact unless its low 9 bits are all ones AND the error of
     * the truncated factor (less than w in this limb) could carry into them. Then take the
     * factor's low limb into account: a 64x128-bit product. */
    if ((upper & 0x1FFu) == 0x1FFu && lower + w < lower) {
        proven_u128_parts_t low = proven_float_mul_u64_u64_to_u128(w, f->lo);
        proven_u64 middle = lower + low.hi;
        if (middle < lower) {
            ++upper;
        }
        /* Still undecided at 192 bits: leave it to the exact layer. */
        if (middle + 1u == 0u && (upper & 0x1FFu) == 0x1FFu && low.lo + w < low.lo) {
            return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
        }
        lower = middle;
    }

    const proven_u64 upperbit = upper >> 63;
    proven_u64 mantissa = upper >> (unsigned)(upperbit + 9u);
    lz += (int)(1u ^ upperbit);

    const proven_i64 real_exponent = exponent - lz;
    if (real_exponent < 1 || real_exponent > 2046) {
        return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;        /* subnormal, zero or infinite */
    }
    /* Exactly between two doubles is possible only with an all-zero tail; round-to-even
     * there needs the exact value. */
    if (lower == 0u && (upper & 0x1FFu) == 0u && (mantissa & 3u) == 1u) {
        return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
    }

    mantissa += 1u;
    mantissa >>= 1;
    proven_i64 biased = real_exponent;
    if (mantissa >= (1ull << 53)) {
        mantissa = 1ull << 52;
        ++biased;
    }
    mantissa &= ~(1ull << 52);
    if (biased > 2046) {
        return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
    }
    *bits_out = mantissa | ((proven_u64)biased << 52);
    return PROVEN_FLOAT_FAST_PATH_SUCCESS;
}

static proven_float_fast_path_result_t proven_float_try_eisel_lemire_direct(const proven_float_decimal_number_t *decimal,
                                                                            proven_u64 *bits_out) {
    if (!decimal->mantissa_fits_u64 || decimal->significant_digits > 19u) {
        return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
    }
    return proven_float_eisel_lemire_core(decimal->mantissa_u64, decimal->exp10, bits_out);
}

/*
 * More than 19 significant digits: w, the first 19 of them, and q, the exponent that keeps the
 * magnitude, put the true value strictly between w * 10^q and (w + 1) * 10^q - strictly, since
 * the digits dropped are not all zero (trailing zeros are already folded into exp10). Rounding
 * is monotonic, so when both bounds round to the same double, so does the value. They disagree
 * only when a rounding boundary falls between them; then the exact layer decides.
 */
static proven_float_fast_path_result_t proven_float_try_eisel_lemire_truncated(const proven_float_decimal_number_t *decimal,
                                                                               proven_u64 *bits_out) {
    if (decimal->significant_digits <= 19u) {
        return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
    }
    const proven_u64 w = decimal->leading19;
    const proven_i64 q = decimal->exp10 + (proven_i64)(decimal->significant_digits - 19u);
    proven_u64 lo_bits = 0;
    proven_u64 hi_bits = 0;
    if (proven_float_eisel_lemire_core(w, q, &lo_bits) != PROVEN_FLOAT_FAST_PATH_SUCCESS ||
        proven_float_eisel_lemire_core(w + 1u, q, &hi_bits) != PROVEN_FLOAT_FAST_PATH_SUCCESS ||
        lo_bits != hi_bits) {
        return PROVEN_FLOAT_FAST_PATH_UNCERTAIN;
    }
    *bits_out = lo_bits;
    return PROVEN_FLOAT_FAST_PATH_SUCCESS;
}
#endif /* !PROVEN_FLOAT_DECIMAL_SMALL */

static proven_err_t proven_float_convert_decimal_impl(const proven_u8 *input, proven_size_t len, double *out,
                                                       proven_float_decimal_stats_t *stats) {
    const proven_u64 max_finite_bits = 0x7fefffffffffffffull;
    proven_float_bigint_t overflow_midpoint;
    proven_float_decimal_number_t decimal;
    proven_u64 floor_bits = 0;
    proven_u64 upper_bits = 0;
    proven_u64 rounded_bits = 0;
#if !PROVEN_FLOAT_DECIMAL_SMALL
    proven_u64 eisel_lemire_bits = 0;
#endif
    double fast = 0.0;

    if (!input || len == 0 || !out) {
        return PROVEN_ERR_INVALID_ARG;
    }
    if (!proven_float_decimal_build_number(input, len, &decimal)) {
        return PROVEN_ERR_OUT_OF_BOUNDS;
    }

    if (stats != 0) {
        ++stats->total_conversions;
    }

    if (decimal.is_zero) {
        if (stats != 0) {
            ++stats->exact_fallback_hits;
        }
        *out = decimal.negative ? proven_float_from_bits(0x8000000000000000ull) : 0.0;
        return PROVEN_OK;
    }

    if (proven_float_try_clinger(&decimal, &fast) == PROVEN_OK) {
        if (stats != 0) {
            ++stats->clinger_fast_path_hits;
        }
        *out = fast;
        return PROVEN_OK;
    }
#if !PROVEN_FLOAT_DECIMAL_SMALL
    if (proven_float_try_eisel_lemire_direct(&decimal, &eisel_lemire_bits) == PROVEN_FLOAT_FAST_PATH_SUCCESS ||
        proven_float_try_eisel_lemire_truncated(&decimal, &eisel_lemire_bits) == PROVEN_FLOAT_FAST_PATH_SUCCESS) {
        if (stats != 0) {
            ++stats->eisel_lemire_fast_path_hits;
            ++stats->eisel_lemire_product_plan_hits;   /* cached-power products only */
        }
        *out = proven_float_from_bits(decimal.negative ? (eisel_lemire_bits | 0x8000000000000000ull) : eisel_lemire_bits);
        return PROVEN_OK;
    }
    {
        proven_float_fast_path_result_t eisel_lemire =
            proven_float_try_eisel_lemire(&decimal, &eisel_lemire_bits, stats);
        if (eisel_lemire == PROVEN_FLOAT_FAST_PATH_SUCCESS) {
            if (stats != 0) {
                ++stats->eisel_lemire_fast_path_hits;
            }
            *out = proven_float_from_bits(decimal.negative ? (eisel_lemire_bits | 0x8000000000000000ull) : eisel_lemire_bits);
            return PROVEN_OK;
        }
    }
#endif

    if (stats != 0) {
        ++stats->exact_fallback_hits;
    }

    {
        proven_size_t dropped_digits = 0;
        bool sticky = false;
        if (!proven_float_decimal_build_significand(input, len, &decimal, &decimal.significand,
                                                    &dropped_digits, &sticky)) {
            return PROVEN_ERR_OUT_OF_BOUNDS;
        }
        /*
         * Digits dropped past the significand cap shift magnitude into exp10 and
         * shorten the significant-digit count; the kept significand still scales
         * to the same magnitude, and significand_sticky carries the dropped tail.
         */
        decimal.exp10 += (proven_i64)dropped_digits;
        decimal.significant_digits -= dropped_digits;
        decimal.significand_sticky = sticky;
    }

    {
        proven_float_exact_compare_state_t compare_state;
        if (!proven_float_prepare_exact_compare_state(&decimal, &compare_state)) {
            return PROVEN_ERR_OUT_OF_BOUNDS;
        }

        proven_i64 adjusted_exp10 = decimal.exp10 + (proven_i64)decimal.significant_digits - 1;
        if (adjusted_exp10 > 309) {
            return PROVEN_ERR_OVERFLOW;
        }
        if (adjusted_exp10 < -350) {
            *out = decimal.negative ? proven_float_from_bits(0x8000000000000000ull) : 0.0;
            return PROVEN_OK;
        }

        proven_float_bigint_from_u64(&overflow_midpoint, (1ull << 54) - 1ull);
        if (proven_float_compare_decimal_to_scaled(&decimal, &compare_state, &overflow_midpoint, 970) >= 0) {
            return PROVEN_ERR_OVERFLOW;
        }

        {
            proven_i64 min_exp2 = -1074;
            proven_i64 max_exp2 = 1023;
            proven_u64 lo = 0;
            proven_u64 hi = max_finite_bits;

            proven_float_decimal_binary_exp_bounds(&decimal, decimal.significant_digits, &min_exp2, &max_exp2);

            if (max_exp2 < -1022) {
                lo = 0u;
                hi = 0x000fffffffffffffull;
            } else {
                if (min_exp2 < -1022) {
                    lo = 0u;
                } else {
                    lo = ((proven_u64)(min_exp2 + 1023) << 52);
                }
                if (max_exp2 < -1022) {
                    hi = 0x000fffffffffffffull;
                } else {
                    hi = (((proven_u64)(max_exp2 + 1023) << 52) | 0x000fffffffffffffull);
                }
            }

            /*
             * Seed the search from a cheap double estimate when one is
             * available. The narrowed window is only adopted after verifying
             * it brackets the true floor, so a wrong estimate costs two extra
             * comparisons and a fall-back to the full range, never a wrong
             * result. When the estimate is good this collapses the 52-bit
             * mantissa search to a handful of iterations.
             */
            {
                proven_u64 est_bits = 0;
                if (proven_float_estimate_value_bits(&decimal, &est_bits)) {
                    const proven_u64 window = 16u;
                    proven_u64 cand_lo;
                    proven_u64 cand_hi;

                    if (est_bits < lo) {
                        est_bits = lo;
                    } else if (est_bits > hi) {
                        est_bits = hi;
                    }
                    cand_lo = (est_bits - lo > window) ? est_bits - window : lo;
                    cand_hi = (hi - est_bits > window) ? est_bits + window : hi;

                    if (proven_float_compare_decimal_to_bits(&decimal, &compare_state, cand_lo) >= 0 &&
                        proven_float_compare_decimal_to_bits(&decimal, &compare_state, cand_hi) < 0) {
                        lo = cand_lo;
                        hi = cand_hi;
                    }
                }
            }

            while (lo < hi) {
                proven_u64 mid = lo + ((hi - lo + 1ull) >> 1);
                int cmp = proven_float_compare_decimal_to_bits(&decimal, &compare_state, mid);
                if (cmp >= 0) {
                    lo = mid;
                } else {
                    hi = mid - 1ull;
                }
            }
            floor_bits = lo;
        }

        if (proven_float_compare_decimal_to_bits(&decimal, &compare_state, floor_bits) == 0) {
            rounded_bits = floor_bits;
        } else if (floor_bits == max_finite_bits) {
            rounded_bits = max_finite_bits;
        } else {
            int cmp_mid = 0;
            upper_bits = floor_bits + 1ull;
            cmp_mid = proven_float_compare_decimal_to_midpoint(&decimal, &compare_state, floor_bits, upper_bits);
            if (cmp_mid < 0) {
                rounded_bits = floor_bits;
            } else if (cmp_mid > 0) {
                rounded_bits = upper_bits;
            } else {
                rounded_bits = (floor_bits & 1ull) == 0ull ? floor_bits : upper_bits;
            }
        }
    }

    if (decimal.negative) {
        rounded_bits |= 0x8000000000000000ull;
    }
    *out = proven_float_from_bits(rounded_bits);
    return PROVEN_OK;
}

proven_err_t proven_float_convert_decimal(const proven_u8 *input, proven_size_t len, double *out) {
    return proven_float_convert_decimal_impl(input, len, out, 0);
}

proven_err_t proven_float_convert_decimal_observed(const proven_u8 *input, proven_size_t len, double *out,
                                                   proven_float_decimal_stats_t *stats) {
    return proven_float_convert_decimal_impl(input, len, out, stats);
}
