/* SPDX-License-Identifier: MIT */
#include "decimal_internal.h"
#define PROVEN_DECIMAL_COMMON
#include "float_decimal_tables.h"

static proven_u32 proven_float_bits_copy_u32(float value) {
    proven_u32 bits = 0;
    memcpy(&bits, &value, sizeof bits);
    return bits;
}

static proven_u64 proven_float_bits_copy_u64(double value) {
    proven_u64 bits = 0;
    memcpy(&bits, &value, sizeof bits);
    return bits;
}

proven_u32 proven_float_bits_f32(float value) {
    return proven_float_bits_copy_u32(value);
}

proven_u64 proven_float_bits_f64(double value) {
    return proven_float_bits_copy_u64(value);
}

proven_u128_parts_t proven_float_mul_u64_u64_to_u128(proven_u64 lhs, proven_u64 rhs) {
#if defined(__SIZEOF_INT128__)
    /* One multiply instruction where the compiler has the type: the four 32-bit partial
     * products below cost ~15 instructions, and this function was 44 % of the exact
     * formatter's instructions on random doubles (2026-11-13, perf on the build host). */
    const unsigned __int128 p = (unsigned __int128)lhs * rhs;
    return (proven_u128_parts_t){ .lo = (proven_u64)p, .hi = (proven_u64)(p >> 64) };
#else
    const proven_u64 lhs_lo = lhs & 0xffffffffu;
    const proven_u64 lhs_hi = lhs >> 32;
    const proven_u64 rhs_lo = rhs & 0xffffffffu;
    const proven_u64 rhs_hi = rhs >> 32;

    const proven_u64 p0 = lhs_lo * rhs_lo;
    const proven_u64 p1 = lhs_lo * rhs_hi;
    const proven_u64 p2 = lhs_hi * rhs_lo;
    const proven_u64 p3 = lhs_hi * rhs_hi;

    const proven_u64 middle = (p0 >> 32) + (p1 & 0xffffffffu) + (p2 & 0xffffffffu);

    proven_u128_parts_t out;
    out.lo = (p0 & 0xffffffffu) | (middle << 32);
    out.hi = p3 + (p1 >> 32) + (p2 >> 32) + (middle >> 32);
    return out;
#endif
}

int proven_float_clz_u64(proven_u64 value) {
    if (value == 0u) {
        return 64;
    }
    int count = 0;
    while ((value & 0x8000000000000000ull) == 0u) {
        value <<= 1;
        ++count;
    }
    return count;
}

static void proven_float_bigint_zero(proven_float_bigint_t *value) {
    if (!value) {
        return;
    }
    value->len = 0;
    memset(value->limbs, 0, sizeof value->limbs);
}

static void proven_float_bigint_trim(proven_float_bigint_t *value) {
    while (value->len > 0 && value->limbs[value->len - 1] == 0) {
        --value->len;
    }
}

static void proven_float_bigint_clear_prefix(proven_float_bigint_t *value, proven_size_t len) {
    if (!value) {
        return;
    }
    if (len > PROVEN_FLOAT_BIGINT_LIMBS) {
        len = PROVEN_FLOAT_BIGINT_LIMBS;
    }
    memset(value->limbs, 0, len * sizeof value->limbs[0]);
    value->len = 0;
}

void proven_float_bigint_from_u64(proven_float_bigint_t *value, proven_u64 u64) {
    if (!value) {
        return;
    }
    value->len = 0;
    if (u64 != 0) {
        value->limbs[0] = u64;
        value->len = 1;
    }
}

#if !PROVEN_FLOAT_DECIMAL_SMALL
static void proven_float_bigint_from_u128_parts(proven_float_bigint_t *value, proven_u128_parts_t u128) {
    if (!value) {
        return;
    }
    value->len = 0;
    if (u128.lo != 0u) {
        value->limbs[0] = u128.lo;
        value->len = 1u;
    }
    if (u128.hi != 0u) {
        value->limbs[value->len++] = u128.hi;
    }
}
#endif

void proven_float_bigint_set_u64(proven_float_bigint_t *value, proven_u64 u64) {
    if (u64 != 0u) {
        value->limbs[0] = u64;
        value->len = 1u;
    } else {
        value->len = 0u;
    }
}

// A zero low limb with a nonzero high one is still two limbs: the high limb is worth 2^64.
void proven_float_bigint_set_u128_parts(proven_float_bigint_t *value, proven_u128_parts_t u128) {
    value->limbs[0] = u128.lo;
    value->limbs[1] = u128.hi;
    value->len = u128.hi != 0u ? 2u : u128.lo != 0u ? 1u : 0u;
}

void proven_float_bigint_copy(proven_float_bigint_t *dst, const proven_float_bigint_t *src) {
    if (!dst || !src) {
        return;
    }
    dst->len = src->len;
    switch (src->len) {
        case 0u:
            break;
        case 1u:
            dst->limbs[0] = src->limbs[0];
            break;
        case 2u:
            dst->limbs[0] = src->limbs[0];
            dst->limbs[1] = src->limbs[1];
            break;
        case 3u:
            dst->limbs[0] = src->limbs[0];
            dst->limbs[1] = src->limbs[1];
            dst->limbs[2] = src->limbs[2];
            break;
        case 4u:
            dst->limbs[0] = src->limbs[0];
            dst->limbs[1] = src->limbs[1];
            dst->limbs[2] = src->limbs[2];
            dst->limbs[3] = src->limbs[3];
            break;
        default:
            memcpy(dst->limbs, src->limbs, src->len * sizeof dst->limbs[0]);
            break;
    }
}

bool proven_float_bigint_mul_small(proven_float_bigint_t *value, proven_u32 mul) {
    if (value->len == 0 || mul == 1u) {
        return true;
    }
    if (mul == 0u) {
        proven_float_bigint_zero(value);
        return true;
    }

    proven_u64 carry = 0;
    for (proven_size_t i = 0; i < value->len; ++i) {
        proven_u128_parts_t product = proven_float_mul_u64_u64_to_u128(value->limbs[i], (proven_u64)mul);
        proven_u64 lo = product.lo + carry;
        proven_u64 hi = product.hi + (lo < product.lo ? 1ull : 0ull);
        value->limbs[i] = lo;
        carry = hi;
    }

    if (carry != 0) {
        if (value->len >= PROVEN_FLOAT_BIGINT_LIMBS) {
            return false;
        }
        value->limbs[value->len++] = carry;
    }
    return true;
}

bool proven_float_bigint_mul_u64(proven_float_bigint_t *value, proven_u64 mul) {
    if (value->len == 0 || mul == 1u) {
        return true;
    }
    if (mul == 0u) {
        proven_float_bigint_zero(value);
        return true;
    }

    proven_u64 carry = 0;
    for (proven_size_t i = 0; i < value->len; ++i) {
        proven_u128_parts_t product = proven_float_mul_u64_u64_to_u128(value->limbs[i], mul);
        proven_u64 lo = product.lo + carry;
        proven_u64 hi = product.hi + (lo < product.lo ? 1ull : 0ull);
        value->limbs[i] = lo;
        carry = hi;
    }

    if (carry != 0) {
        if (value->len >= PROVEN_FLOAT_BIGINT_LIMBS) {
            return false;
        }
        value->limbs[value->len++] = carry;
    }
    return true;
}

bool proven_float_bigint_add_small(proven_float_bigint_t *value, proven_u32 add) {
    if (value->len == 0) {
        if (add == 0u) {
            return true;
        }
        value->limbs[0] = (proven_u64)add;
        value->len = 1;
        return true;
    }

    proven_u64 carry = (proven_u64)add;
    for (proven_size_t i = 0; i < value->len && carry != 0; ++i) {
        proven_u64 next = value->limbs[i] + carry;
        carry = next < value->limbs[i] ? 1ull : 0ull;
        value->limbs[i] = next;
    }
    if (carry != 0) {
        if (value->len >= PROVEN_FLOAT_BIGINT_LIMBS) {
            return false;
        }
        value->limbs[value->len++] = carry;
    }
    return true;
}

/* dst += src. Used by the Dragon4 shortest digit generator. */
bool proven_float_bigint_add(proven_float_bigint_t *dst, const proven_float_bigint_t *src) {
    proven_size_t max_len = dst->len > src->len ? dst->len : src->len;
    proven_u64 carry = 0;

    if (max_len > PROVEN_FLOAT_BIGINT_LIMBS) {
        return false;
    }
    for (proven_size_t i = 0; i < max_len; ++i) {
        proven_u64 lhs = i < dst->len ? dst->limbs[i] : 0ull;
        proven_u64 rhs = i < src->len ? src->limbs[i] : 0ull;
        proven_u64 sum = lhs + rhs;
        proven_u64 carry_out = sum < lhs ? 1ull : 0ull;
        sum += carry;
        if (sum < carry) {
            carry_out += 1ull;
        }
        dst->limbs[i] = sum;
        carry = carry_out;
    }
    dst->len = max_len;
    while (carry != 0) {
        if (dst->len >= PROVEN_FLOAT_BIGINT_LIMBS) {
            return false;
        }
        dst->limbs[dst->len++] = carry;
        carry = 0;
    }
    proven_float_bigint_trim(dst);
    return true;
}


bool proven_float_bigint_mul_factor(proven_float_bigint_t *value, const proven_float_bigint_t *factor) {
    proven_float_bigint_t product;

    if (!value || !factor) {
        return false;
    }
    if (value->len == 0 || factor->len == 0) {
        proven_float_bigint_zero(value);
        return true;
    }
    if (factor->len == 1u) {
        return proven_float_bigint_mul_u64(value, factor->limbs[0]);
    }
    if (value->len + factor->len > PROVEN_FLOAT_BIGINT_LIMBS) {
        return false;
    }
#if defined(__SIZEOF_INT128__)
    if (factor->len == 2u) {
        const unsigned __int128 f0 = factor->limbs[0];
        const unsigned __int128 f1 = factor->limbs[1];

        proven_float_bigint_clear_prefix(&product, value->len + 2u);
        for (proven_size_t i = 0; i < value->len; ++i) {
            unsigned __int128 a = value->limbs[i];
            unsigned __int128 acc0 = (unsigned __int128)product.limbs[i] + a * f0;
            unsigned __int128 acc1 = (unsigned __int128)product.limbs[i + 1u] + (acc0 >> 64) + a * f1;

            product.limbs[i] = (proven_u64)acc0;
            product.limbs[i + 1u] = (proven_u64)acc1;

            {
                unsigned __int128 carry = acc1 >> 64;
                proven_size_t k = i + 2u;
                while (carry != 0u) {
                    unsigned __int128 next = (unsigned __int128)product.limbs[k] + carry;
                    product.limbs[k] = (proven_u64)next;
                    carry = next >> 64;
                    ++k;
                }
            }
        }

        product.len = value->len + 2u;
        proven_float_bigint_trim(&product);
        *value = product;
        return true;
    }
#endif

    proven_float_bigint_clear_prefix(&product, value->len + factor->len);
    for (proven_size_t i = 0; i < value->len; ++i) {
        proven_u64 carry = 0;

        for (proven_size_t j = 0; j < factor->len; ++j) {
            proven_u128_parts_t mul = proven_float_mul_u64_u64_to_u128(value->limbs[i], factor->limbs[j]);
            proven_u64 acc = product.limbs[i + j] + mul.lo;
            proven_u64 carry_out = acc < product.limbs[i + j] ? 1ull : 0ull;

            acc += carry;
            if (acc < carry) {
                carry_out += 1ull;
            }

            product.limbs[i + j] = acc;
            carry = mul.hi + carry_out;
        }

        {
            proven_size_t k = i + factor->len;
            while (carry != 0u) {
                proven_u64 acc = product.limbs[k] + carry;
                carry = acc < product.limbs[k] ? 1ull : 0ull;
                product.limbs[k] = acc;
                ++k;
            }
        }
    }

    product.len = value->len + factor->len;
    proven_float_bigint_trim(&product);
    *value = product;
    return true;
}

bool proven_float_bigint_copy_mul_factor(proven_float_bigint_t *dst, const proven_float_bigint_t *src,
                                                const proven_float_bigint_t *factor) {
    proven_float_bigint_t product;

    if (!dst || !src || !factor) {
        return false;
    }
    if (src->len == 0u || factor->len == 0u) {
        proven_float_bigint_zero(dst);
        return true;
    }
    if (src->len + factor->len > PROVEN_FLOAT_BIGINT_LIMBS) {
        return false;
    }
#if defined(__SIZEOF_INT128__)
    if (factor->len == 1u) {
        proven_u64 mul = factor->limbs[0];

        if (mul == 0u) {
            proven_float_bigint_zero(dst);
            return true;
        }
        product.len = 0u;
        {
            proven_u64 carry = 0u;
            for (proven_size_t i = 0; i < src->len; ++i) {
                proven_u128_parts_t prod = proven_float_mul_u64_u64_to_u128(src->limbs[i], mul);
                proven_u64 lo = prod.lo + carry;
                proven_u64 carry_out = prod.hi + (lo < prod.lo ? 1ull : 0ull);
                product.limbs[i] = lo;
                carry = carry_out;
            }
            if (carry != 0u) {
                product.limbs[src->len] = carry;
                product.len = src->len + 1u;
            } else {
                product.len = src->len;
            }
        }
        *dst = product;
        return true;
    }
    if (factor->len == 2u) {
        proven_float_bigint_clear_prefix(&product, src->len + 2u);
        const unsigned __int128 f0 = factor->limbs[0];
        const unsigned __int128 f1 = factor->limbs[1];

        for (proven_size_t i = 0; i < src->len; ++i) {
            unsigned __int128 a = src->limbs[i];
            unsigned __int128 acc0 = (unsigned __int128)product.limbs[i] + a * f0;
            unsigned __int128 acc1 = (unsigned __int128)product.limbs[i + 1u] + (acc0 >> 64) + a * f1;

            product.limbs[i] = (proven_u64)acc0;
            product.limbs[i + 1u] = (proven_u64)acc1;

            {
                unsigned __int128 carry = acc1 >> 64;
                proven_size_t k = i + 2u;
                while (carry != 0u) {
                    unsigned __int128 next = (unsigned __int128)product.limbs[k] + carry;
                    product.limbs[k] = (proven_u64)next;
                    carry = next >> 64;
                    ++k;
                }
            }
        }

        product.len = src->len + 2u;
        proven_float_bigint_trim(&product);
        *dst = product;
        return true;
    }
#endif
    proven_float_bigint_clear_prefix(&product, src->len + factor->len);
    for (proven_size_t i = 0; i < src->len; ++i) {
        proven_u64 carry = 0;

        for (proven_size_t j = 0; j < factor->len; ++j) {
            proven_u128_parts_t mul = proven_float_mul_u64_u64_to_u128(src->limbs[i], factor->limbs[j]);
            proven_u64 acc = product.limbs[i + j] + mul.lo;
            proven_u64 carry_out = acc < product.limbs[i + j] ? 1ull : 0ull;

            acc += carry;
            if (acc < carry) {
                carry_out += 1ull;
            }

            product.limbs[i + j] = acc;
            carry = mul.hi + carry_out;
        }

        {
            proven_size_t k = i + factor->len;
            while (carry != 0u) {
                proven_u64 acc = product.limbs[k] + carry;
                carry = acc < product.limbs[k] ? 1ull : 0ull;
                product.limbs[k] = acc;
                ++k;
            }
        }
    }

    product.len = src->len + factor->len;
    proven_float_bigint_trim(&product);
    *dst = product;
    return true;
}

bool proven_float_bigint_mul_u64_factor(proven_float_bigint_t *dst, proven_u64 src, const proven_float_bigint_t *factor) {
    if (!dst || !factor) {
        return false;
    }
    if (src == 0u || factor->len == 0u) {
        proven_float_bigint_zero(dst);
        return true;
    }

    dst->len = 0u;
    {
        proven_u64 carry = 0u;
        proven_size_t i = 0u;

        for (; i < factor->len; ++i) {
            proven_u128_parts_t prod = proven_float_mul_u64_u64_to_u128(src, factor->limbs[i]);
            proven_u64 lo = prod.lo + carry;
            proven_u64 carry_out = lo < prod.lo ? 1ull : 0ull;
            dst->limbs[i] = lo;
            carry = prod.hi + carry_out;
        }

        if (carry != 0u) {
            dst->limbs[i] = carry;
            dst->len = factor->len + 1u;
        } else {
            dst->len = factor->len;
        }
    }
    return true;
}

bool proven_float_bigint_shl_bits(proven_float_bigint_t *value, proven_i64 shift) {
    if (shift <= 0 || value->len == 0) {
        return true;
    }

    proven_size_t limb_shift = (proven_size_t)(shift / 64);
    unsigned bit_shift = (unsigned)(shift % 64);

    if (value->len + limb_shift + (bit_shift != 0u ? 1u : 0u) > PROVEN_FLOAT_BIGINT_LIMBS) {
        return false;
    }

    if (limb_shift != 0u) {
        memmove(&value->limbs[limb_shift], &value->limbs[0], value->len * sizeof value->limbs[0]);
        memset(&value->limbs[0], 0, limb_shift * sizeof value->limbs[0]);
        value->len += limb_shift;
    }

    if (bit_shift != 0u) {
        if (limb_shift == 0u && value->len <= 2u) {
            proven_u64 carry = 0;
            if (value->len >= 1u) {
                proven_u64 next_carry = value->limbs[0] >> (64u - bit_shift);
                value->limbs[0] = (value->limbs[0] << bit_shift) | carry;
                carry = next_carry;
            }
            if (value->len == 2u) {
                proven_u64 next_carry = value->limbs[1] >> (64u - bit_shift);
                value->limbs[1] = (value->limbs[1] << bit_shift) | carry;
                carry = next_carry;
            }
            if (carry != 0u) {
                value->limbs[value->len++] = carry;
            }
            return true;
        }

        proven_u64 carry = 0;
        for (proven_size_t i = limb_shift; i < value->len; ++i) {
            proven_u64 next_carry = value->limbs[i] >> (64u - bit_shift);
            value->limbs[i] = (value->limbs[i] << bit_shift) | carry;
            carry = next_carry;
        }
        if (carry != 0u) {
            if (value->len >= PROVEN_FLOAT_BIGINT_LIMBS) {
                return false;
            }
            value->limbs[value->len++] = carry;
        }
    }

    return true;
}

int proven_float_bigint_cmp(const proven_float_bigint_t *lhs, const proven_float_bigint_t *rhs) {
    if (lhs->len < rhs->len) {
        return -1;
    }
    if (lhs->len > rhs->len) {
        return 1;
    }
    for (proven_size_t i = lhs->len; i > 0; --i) {
        proven_u64 a = lhs->limbs[i - 1];
        proven_u64 b = rhs->limbs[i - 1];
        if (a < b) {
            return -1;
        }
        if (a > b) {
            return 1;
        }
    }
    return 0;
}

static int proven_float_bigint_cmp_shift_left(const proven_float_bigint_t *lhs, proven_size_t shift, const proven_float_bigint_t *rhs) {
    proven_size_t lhs_len = 0u;
    proven_size_t rhs_len = 0u;
    proven_size_t max_len = 0u;
    proven_size_t i = 0u;
    proven_size_t limb_shift = shift / 64u;
    unsigned bit_shift = (unsigned)(shift % 64u);
    proven_u64 top = 0u;

    if (!lhs || !rhs) {
        return -1;
    }
    if (lhs->len == 0u || rhs->len == 0u || shift == 0u) {
        return proven_float_bigint_cmp(lhs, rhs);
    }

    lhs_len = lhs->len + limb_shift;
    if (bit_shift != 0u) {
        top = lhs->limbs[lhs->len - 1u] >> (64u - bit_shift);
        if (top != 0u) {
            ++lhs_len;
        }
    }
    rhs_len = rhs->len;

    if (lhs_len < rhs_len) {
        return -1;
    }
    if (lhs_len > rhs_len) {
        return 1;
    }

    max_len = lhs_len;
    if (bit_shift == 0u) {
        for (i = max_len; i > 0u; --i) {
            /* Positions below limb_shift are the zero padding introduced by the
             * left shift; comparing them against rhs is what decides ties when
             * all higher limbs are equal. Reading lhs there would underflow. */
            proven_u64 a = (i - 1u >= limb_shift) ? lhs->limbs[i - 1u - limb_shift] : 0u;
            proven_u64 b = rhs->limbs[i - 1u];
            if (a < b) {
                return -1;
            }
            if (a > b) {
                return 1;
            }
        }
        return 0;
    }

    if (top != 0u) {
        proven_u64 b = rhs->limbs[max_len - 1u];
        if (top < b) {
            return -1;
        }
        if (top > b) {
            return 1;
        }
        --max_len;
    }

    if (max_len > limb_shift + 1u) {
        for (i = max_len; i > limb_shift + 1u; --i) {
            proven_u64 a = (lhs->limbs[i - 1u - limb_shift] << bit_shift) |
                           (lhs->limbs[i - 2u - limb_shift] >> (64u - bit_shift));
            proven_u64 b = rhs->limbs[i - 1u];
            if (a < b) {
                return -1;
            }
            if (a > b) {
                return 1;
            }
        }
    }

    {
        proven_u64 a = lhs->limbs[0] << bit_shift;
        proven_u64 b = rhs->limbs[limb_shift];

        if (a < b) {
            return -1;
        }
        if (a > b) {
            return 1;
        }
    }

    {
        proven_u64 lower_nonzero = 0u;

        for (i = limb_shift; i > 0u; --i) {
            lower_nonzero |= rhs->limbs[i - 1u];
        }
        if (lower_nonzero != 0u) {
            return -1;
        }
    }

    return 0;
}

/* Number of 32-bit limbs that back a bigint of PROVEN_FLOAT_BIGINT_LIMBS u64s. */
#define PROVEN_FLOAT_BIGINT_LIMBS32 (PROVEN_FLOAT_BIGINT_LIMBS * 2u)

static int proven_float_nlz_u32(proven_u32 value) {
    int count = 0;
    if (value == 0u) {
        return 32;
    }
    while ((value & 0x80000000u) == 0u) {
        value <<= 1;
        ++count;
    }
    return count;
}

/* Pack a base-2^64 bigint into base-2^32 limbs (little-endian). Returns the
 * number of significant 32-bit limbs (trailing zeros trimmed). */
static proven_size_t proven_float_bigint_to_u32(const proven_float_bigint_t *value, proven_u32 *out) {
    proven_size_t n = 0;
    for (proven_size_t i = 0; i < value->len; ++i) {
        out[2u * i] = (proven_u32)(value->limbs[i] & 0xffffffffu);
        out[2u * i + 1u] = (proven_u32)(value->limbs[i] >> 32);
    }
    n = value->len * 2u;
    while (n > 0u && out[n - 1u] == 0u) {
        --n;
    }
    return n;
}

/* Rebuild a base-2^64 bigint from base-2^32 limbs (little-endian, len32 of them). */
static void proven_float_bigint_from_u32(proven_float_bigint_t *value, const proven_u32 *in, proven_size_t len32) {
    proven_size_t len64 = (len32 + 1u) / 2u;
    proven_float_bigint_zero(value);
    for (proven_size_t i = 0; i < len64; ++i) {
        proven_u64 lo = in[2u * i];
        proven_u64 hi = (2u * i + 1u < len32) ? in[2u * i + 1u] : 0u;
        value->limbs[i] = lo | (hi << 32);
    }
    value->len = len64;
    proven_float_bigint_trim(value);
}

/*
 * Knuth Algorithm D long division on base-2^32 limbs (after Hacker's Delight
 * "divmnu"). Computes q = floor(u / v) and r = u mod v, where u has m limbs and
 * v has n >= 1 limbs (v[n-1] != 0). q receives m-n+1 limbs, r receives n limbs.
 * Requires m >= n. The normalization shift is applied with 64-bit arithmetic so
 * a zero shift never triggers an out-of-range 32-bit shift.
 */
static void proven_float_bigint_divmnu32(proven_u32 *q, proven_u32 *r,
                                         const proven_u32 *u, const proven_u32 *v,
                                         proven_size_t m, proven_size_t n) {
    const proven_u64 base = 0x100000000ull; /* 2^32 */
    proven_u32 un[PROVEN_FLOAT_BIGINT_LIMBS32 + 2u];
    proven_u32 vn[PROVEN_FLOAT_BIGINT_LIMBS32 + 1u];
    int s;
    proven_size_t i;
    proven_size_t j;

    if (n == 1u) {
        proven_u64 rem = 0u;
        for (j = m; j > 0u; --j) {
            proven_u64 cur = rem * base + u[j - 1u];
            q[j - 1u] = (proven_u32)(cur / v[0]);
            rem = cur - (proven_u64)q[j - 1u] * v[0];
        }
        if (r) {
            r[0] = (proven_u32)rem;
        }
        return;
    }

    s = proven_float_nlz_u32(v[n - 1u]);
    for (i = n - 1u; i > 0u; --i) {
        proven_u64 hi = (proven_u64)v[i] << s;
        proven_u64 lo = s ? ((proven_u64)v[i - 1u] >> (32 - s)) : 0u;
        vn[i] = (proven_u32)(hi | lo);
    }
    vn[0] = (proven_u32)((proven_u64)v[0] << s);

    un[m] = (proven_u32)(s ? ((proven_u64)u[m - 1u] >> (32 - s)) : 0u);
    for (i = m - 1u; i > 0u; --i) {
        proven_u64 hi = (proven_u64)u[i] << s;
        proven_u64 lo = s ? ((proven_u64)u[i - 1u] >> (32 - s)) : 0u;
        un[i] = (proven_u32)(hi | lo);
    }
    un[0] = (proven_u32)((proven_u64)u[0] << s);

    for (j = m - n + 1u; j > 0u; --j) {
        proven_size_t jj = j - 1u;
        proven_u64 num = (proven_u64)un[jj + n] * base + un[jj + n - 1u];
        proven_u64 qhat = num / vn[n - 1u];
        proven_u64 rhat = num - qhat * vn[n - 1u];
        proven_i64 k;
        proven_i64 t;

        while (qhat >= base || qhat * vn[n - 2u] > base * rhat + un[jj + n - 2u]) {
            --qhat;
            rhat += vn[n - 1u];
            if (rhat >= base) {
                break;
            }
        }

        k = 0;
        for (i = 0; i < n; ++i) {
            proven_u64 p = qhat * vn[i];
            t = (proven_i64)un[i + jj] - k - (proven_i64)(p & 0xffffffffu);
            un[i + jj] = (proven_u32)t;
            k = (proven_i64)(p >> 32) - (t >> 32);
        }
        t = (proven_i64)un[jj + n] - k;
        un[jj + n] = (proven_u32)t;

        q[jj] = (proven_u32)qhat;
        if (t < 0) {
            --q[jj];
            k = 0;
            for (i = 0; i < n; ++i) {
                proven_u64 sum = (proven_u64)un[i + jj] + vn[i] + (proven_u64)k;
                un[i + jj] = (proven_u32)sum;
                k = (proven_i64)(sum >> 32);
            }
            un[jj + n] = (proven_u32)((proven_u64)un[jj + n] + (proven_u64)k);
        }
    }

    if (r) {
        for (i = 0; i < n; ++i) {
            proven_u64 lo = (proven_u64)un[i] >> s;
            proven_u64 hi = s ? ((proven_u64)un[i + 1u] << (32 - s)) : 0u;
            r[i] = (proven_u32)(lo | hi);
        }
    }
}

/*
 * Computes quot = floor(num / den) and rem = num mod den for base-2^64 bigints.
 * Either output may be null. Returns false on division by zero. The quotient and
 * remainder always fit because they are no larger than num.
 */
bool proven_float_bigint_divmod(const proven_float_bigint_t *num,
                                       const proven_float_bigint_t *den,
                                       proven_float_bigint_t *quot,
                                       proven_float_bigint_t *rem) {
    proven_u32 u[PROVEN_FLOAT_BIGINT_LIMBS32 + 1u];
    proven_u32 v[PROVEN_FLOAT_BIGINT_LIMBS32 + 1u];
    proven_u32 q[PROVEN_FLOAT_BIGINT_LIMBS32 + 1u];
    proven_u32 r[PROVEN_FLOAT_BIGINT_LIMBS32 + 1u];
    proven_size_t m;
    proven_size_t n;

    if (!num || !den) {
        return false;
    }
    n = proven_float_bigint_to_u32(den, v);
    if (n == 0u) {
        return false; /* division by zero */
    }
    m = proven_float_bigint_to_u32(num, u);

    if (m < n) {
        /* num < den: quotient 0, remainder = num. */
        if (quot) {
            proven_float_bigint_zero(quot);
        }
        if (rem) {
            proven_float_bigint_copy(rem, num);
        }
        return true;
    }

    proven_float_bigint_divmnu32(q, r, u, v, m, n);

    if (quot) {
        proven_float_bigint_from_u32(quot, q, m - n + 1u);
    }
    if (rem) {
        proven_float_bigint_from_u32(rem, r, n);
    }
    return true;
}

bool proven_float_bigint_divmod_u64(const proven_u64 *num, proven_size_t nlen,
                                    const proven_u64 *den, proven_size_t dlen,
                                    proven_u64 *quot, proven_size_t *qlen,
                                    proven_u64 *rem, proven_size_t *rlen) {
    proven_float_bigint_t bnum;
    proven_float_bigint_t bden;
    proven_float_bigint_t bquot;
    proven_float_bigint_t brem;
    proven_size_t i;

    if (!num || !den || !quot || !qlen || !rem || !rlen) {
        return false;
    }
    if (nlen > PROVEN_FLOAT_BIGINT_LIMBS || dlen > PROVEN_FLOAT_BIGINT_LIMBS) {
        return false;
    }

    proven_float_bigint_zero(&bnum);
    proven_float_bigint_zero(&bden);
    for (i = 0; i < nlen; ++i) {
        bnum.limbs[i] = num[i];
    }
    bnum.len = nlen;
    proven_float_bigint_trim(&bnum);
    for (i = 0; i < dlen; ++i) {
        bden.limbs[i] = den[i];
    }
    bden.len = dlen;
    proven_float_bigint_trim(&bden);

    if (!proven_float_bigint_divmod(&bnum, &bden, &bquot, &brem)) {
        return false;
    }

    for (i = 0; i < bquot.len; ++i) {
        quot[i] = bquot.limbs[i];
    }
    *qlen = bquot.len;
    for (i = 0; i < brem.len; ++i) {
        rem[i] = brem.limbs[i];
    }
    *rlen = brem.len;
    return true;
}


/*
 * Multiplies value by an exact 5^exp10 using exponentiation by squaring, so the
 * cost grows with log(exp10) big multiplies rather than exp10 single-limb ones.
 * This matters for the formatter's scientific path at extreme exponents.
 */
/* 5^0 .. 5^27: 5^27 is the largest power of five that fits in a u64. Multiplying by
 * whole chunks of 27 turns a 350-step loop into thirteen single-limb multiplies. */
#define PROVEN_FLOAT_POW5_U64_MAX_E 27

bool proven_float_bigint_mul_pow5(proven_float_bigint_t *value, proven_i64 exp10) {
    proven_i64 e = exp10;

    if (e <= 0) {
        return true;
    }

    /*
     * Multiply by 5^27 at a time.
     *
     * This used to multiply by 5, one limb-multiply per unit of exponent, for e <= 64 -
     * and above that it ran exponentiation-by-squaring over full big integers, copying
     * the whole thing at every step. Both are unnecessary: 5^27 is the largest power of
     * five that fits in a u64, so any exponent can be consumed 27 at a time with the same
     * single-limb multiply. 5^350 - the top of the range the exact fallback needs - costs
     * thirteen multiplies instead of 350, or instead of nine squarings of a growing
     * bigint. It matters because the exact tier is on the correctness path for every
     * boundary-adjacent decimal, and it had just become the only way to build 5^q.
     */
    while (e > PROVEN_FLOAT_POW5_U64_MAX_E) {
        if (!proven_float_bigint_mul_u64(value, proven_float_cached_pow5_u64[PROVEN_FLOAT_POW5_U64_MAX_E])) {
            return false;
        }
        e -= PROVEN_FLOAT_POW5_U64_MAX_E;
    }
    return proven_float_bigint_mul_u64(value, proven_float_cached_pow5_u64[e]);
}

bool proven_float_bigint_build_pow5_cached(proven_i64 exp10, proven_float_bigint_t *out) {
    proven_size_t q = 0;
    proven_u128_parts_t wide = {0};

    if (!out || exp10 < 0) {
        return false;
    }

    q = (proven_size_t)exp10;
    out->len = 0u;

#if !PROVEN_FLOAT_DECIMAL_SMALL
    if (q <= PROVEN_FLOAT_CACHED_POW5_U128_MAX_Q) {
        proven_float_bigint_from_u128_parts(out, (proven_u128_parts_t){
            .lo = proven_float_cached_pow5_u128[q].lo,
            .hi = proven_float_cached_pow5_u128[q].hi,
        });
        return true;
    }
#endif

    /*
     * Everything above the exact table is built by multiplication, not looked up.
     *
     * It used to take proven_float_cached_pow5_scaled_u128[q] - the Eisel-Lemire table -
     * and shift it left. That table holds a 128-bit mantissa ROUNDED to 128 bits, and
     * 5^q is odd, so `entry << shift` is exactly 5^q only when shift is 0. For every
     * 56 <= q <= 350 it was off, by about 1e-38 relative:
     *
     *     q=55  table ...078124   exact ...078125
     *
     * This is the fallback whose entire job is to be EXACT. It is the thing that decides,
     * bit for bit, which way a decimal sitting on a rounding boundary goes - and it was
     * comparing against a corrupted power of five. Every exact halfway value in that
     * window rounded the same direction instead of to even (up for a negative exponent,
     * down for a positive one), and a differential run against glibc found 2,923 of them.
     * The library's central promise - correctly rounded, ties to even, bit-identical to a
     * correct strtod - was false for any input with 20 or more significant digits in that
     * exponent range.
     *
     * The bigint multiply below is slower. It is also right, and this path is the slow
     * path by construction: Clinger and Eisel-Lemire already answer the common cases.
     */
    (void)wide;

    out->limbs[0] = 1u;
    out->len = 1u;
    return proven_float_bigint_mul_pow5(out, (proven_i64)q);
}

void proven_float_f64_to_scaled(proven_u64 bits, proven_u64 *mantissa, proven_i64 *exp2) {
    proven_u64 frac = bits & 0x000fffffffffffffull;
    proven_u64 exp = (bits >> 52) & 0x7ffull;

    if (bits == 0) {
        *mantissa = 0;
        *exp2 = -1074;
    } else if (exp == 0) {
        *mantissa = frac;
        *exp2 = -1074;
    } else {
        *mantissa = (1ull << 52) | frac;
        *exp2 = (proven_i64)exp - 1075;
    }
}

int proven_float_compare_bigints_with_exp2(const proven_float_bigint_t *lhs_int, proven_i64 lhs_exp2,
                                                  const proven_float_bigint_t *rhs_int, proven_i64 rhs_exp2) {
    if (!lhs_int || !rhs_int) {
        return -1;
    }

    if (lhs_exp2 > rhs_exp2) {
        return proven_float_bigint_cmp_shift_left(lhs_int, (proven_size_t)(lhs_exp2 - rhs_exp2), rhs_int);
    }

    if (rhs_exp2 > lhs_exp2) {
        return -proven_float_bigint_cmp_shift_left(rhs_int, (proven_size_t)(rhs_exp2 - lhs_exp2), lhs_int);
    }

    return proven_float_bigint_cmp(lhs_int, rhs_int);
}
