/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_DECIMAL_INTERNAL_H
#define PROVEN_DECIMAL_INTERNAL_H


#include "float_decimal.h"
#include "proven/float_config.h"
#if !defined(PROVEN_FREESTANDING)
#include <string.h>
#else
/* A freestanding build may have no C library headers at all (bare Clang for wasm32 has none), so
 * the three runtime services this file uses are declared rather than included. They are among
 * the four the freestanding contract requires of the environment (B-034). */
void *memcpy(void *dst, const void *src, proven_size_t n);
void *memmove(void *dst, const void *src, proven_size_t n);
void *memset(void *dst, int value, proven_size_t n);
#endif
/*
 * PROVEN_FLOAT_BIGINT_LIMBS, PROVEN_FLOAT_BIGINT_SCALE_HEADROOM, and
 * PROVEN_FLOAT_MAX_SIGNIFICAND_DIGITS come from proven/float_config.h so the big
 * integer capacity (and thus the exact-fallback stack footprint) is tunable at
 * build time. Any binary64 value or rounding midpoint has an exact decimal
 * expansion of at most 767 significant digits, which the default cap covers;
 * further nonzero digits only push the value strictly upward and are recorded by
 * significand_sticky instead of being stored, bounding the bigint work for
 * arbitrarily long inputs.
 */
typedef struct {
    proven_u64 limbs[PROVEN_FLOAT_BIGINT_LIMBS];
    proven_size_t len;
} proven_float_bigint_t;

int proven_float_clz_u64(proven_u64 value);
void proven_float_bigint_from_u64(proven_float_bigint_t *value, proven_u64 u64);
void proven_float_bigint_set_u64(proven_float_bigint_t *value, proven_u64 u64);
void proven_float_bigint_set_u128_parts(proven_float_bigint_t *value, proven_u128_parts_t u128);
void proven_float_bigint_copy(proven_float_bigint_t *dst, const proven_float_bigint_t *src);
bool proven_float_bigint_mul_small(proven_float_bigint_t *value, proven_u32 mul);
bool proven_float_bigint_mul_u64(proven_float_bigint_t *value, proven_u64 mul);
bool proven_float_bigint_add_small(proven_float_bigint_t *value, proven_u32 add);
bool proven_float_bigint_add(proven_float_bigint_t *dst, const proven_float_bigint_t *src);
bool proven_float_bigint_mul_factor(proven_float_bigint_t *value, const proven_float_bigint_t *factor);
bool proven_float_bigint_copy_mul_factor(proven_float_bigint_t *dst, const proven_float_bigint_t *src,
                                                const proven_float_bigint_t *factor);
bool proven_float_bigint_mul_u64_factor(proven_float_bigint_t *dst, proven_u64 src, const proven_float_bigint_t *factor);
bool proven_float_bigint_shl_bits(proven_float_bigint_t *value, proven_i64 shift);
int proven_float_bigint_cmp(const proven_float_bigint_t *lhs, const proven_float_bigint_t *rhs);
bool proven_float_bigint_divmod(const proven_float_bigint_t *num,
                                       const proven_float_bigint_t *den,
                                       proven_float_bigint_t *quot,
                                       proven_float_bigint_t *rem);
bool proven_float_bigint_mul_pow5(proven_float_bigint_t *value, proven_i64 exp10);
bool proven_float_bigint_build_pow5_cached(proven_i64 exp10, proven_float_bigint_t *out);
void proven_float_f64_to_scaled(proven_u64 bits, proven_u64 *mantissa, proven_i64 *exp2);
int proven_float_compare_bigints_with_exp2(const proven_float_bigint_t *lhs_int, proven_i64 lhs_exp2,
                                                  const proven_float_bigint_t *rhs_int, proven_i64 rhs_exp2);

#endif /* PROVEN_DECIMAL_INTERNAL_H */
