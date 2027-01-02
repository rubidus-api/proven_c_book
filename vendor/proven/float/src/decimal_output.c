/* SPDX-License-Identifier: MIT */
#include "decimal_internal.h"
#define PROVEN_DECIMAL_OUTPUT
#include "float_decimal_tables.h"

/* Upper bound on 18-digit chunks needed to print a full-capacity big integer. */
#define PROVEN_FLOAT_DECIMAL_CHUNKS ((PROVEN_FLOAT_BIGINT_LIMBS * 20u) / 18u + 2u)

/*
 * Writes the decimal digits of a big integer, most significant first, to out
 * (counted, no sign). Returns the digit count, or -1 if out is too small.
 * A zero value yields "0". Digits are extracted 18 at a time via division by
 * 10^18 (a single-limb divisor, so the fast division path is used).
 */
static int proven_float_bigint_to_decimal(const proven_float_bigint_t *value, char *out, proven_size_t out_cap) {
    proven_u64 chunks[PROVEN_FLOAT_DECIMAL_CHUNKS];
    proven_float_bigint_t work;
    proven_float_bigint_t divisor;
    proven_float_bigint_t quot;
    proven_float_bigint_t rem;
    proven_size_t nchunks = 0;
    proven_size_t pos = 0;
    proven_size_t i;

    if (!out || out_cap == 0u) {
        return -1;
    }
    if (value->len == 0u) {
        out[0] = '0';
        return 1;
    }

    proven_float_bigint_set_u64(&divisor, 1000000000000000000ull); /* 10^18 */
    proven_float_bigint_copy(&work, value);
    while (work.len != 0u) {
        if (nchunks >= PROVEN_FLOAT_DECIMAL_CHUNKS) {
            return -1;
        }
        if (work.len == 1u) {
            /* The last limb: two chunks at most, by machine division - the general divmod
             * cost more than the rest of a six-digit %g. */
            proven_u64 w = work.limbs[0];
            chunks[nchunks++] = w % 1000000000000000000ull;
            w /= 1000000000000000000ull;
            if (w != 0u) {
                if (nchunks >= PROVEN_FLOAT_DECIMAL_CHUNKS) {
                    return -1;
                }
                chunks[nchunks++] = w;
            }
            break;
        }
        if (!proven_float_bigint_divmod(&work, &divisor, &quot, &rem)) {
            return -1;
        }
        chunks[nchunks++] = (rem.len != 0u) ? rem.limbs[0] : 0u;
        proven_float_bigint_copy(&work, &quot);
    }

    /* Most significant chunk: no leading zeros. */
    {
        char tmp[20];
        proven_size_t tlen = 0;
        proven_u64 v = chunks[nchunks - 1u];
        if (v == 0u) {
            tmp[tlen++] = '0';
        } else {
            char rev[20];
            proven_size_t rl = 0;
            while (v != 0u) {
                rev[rl++] = (char)('0' + (int)(v % 10u));
                v /= 10u;
            }
            while (rl > 0u) {
                tmp[tlen++] = rev[--rl];
            }
        }
        if (pos + tlen > out_cap) {
            return -1;
        }
        for (i = 0; i < tlen; ++i) {
            out[pos++] = tmp[i];
        }
    }
    /* Remaining chunks: exactly 18 zero-padded digits each. */
    for (i = nchunks - 1u; i > 0u; --i) {
        proven_u64 v = chunks[i - 1u];
        char tmp[18];
        proven_size_t d;
        for (d = 18u; d > 0u; --d) {
            tmp[d - 1u] = (char)('0' + (int)(v % 10u));
            v /= 10u;
        }
        if (pos + 18u > out_cap) {
            return -1;
        }
        for (d = 0; d < 18u; ++d) {
            out[pos++] = tmp[d];
        }
    }

    return (int)pos;
}

/*
 * Computes Q = round-half-to-even(|value| * 10^scale_exp10) as an exact integer
 * and writes its decimal digits (most significant first, no sign) to out. Returns
 * the digit count, or -1 on capacity overflow. value must be finite. A value of
 * zero yields "0". This is the exact engine shared by the fixed-precision and
 * scientific formatters.
 */
/* floor(|value| * 10^scale_exp10) in *quot, the remainder in *rem over the divisor *den.
 * |value| = m * 2^e2 with m != 0. */
static bool proven_float_scaled_divmod(proven_u64 m, proven_i64 e2, proven_i64 scale_exp10, proven_float_bigint_t *quot,
                                       proven_float_bigint_t *rem, proven_float_bigint_t *den) {
    proven_float_bigint_t num;
    proven_i64 twoexp;

    /* |value| * 10^F = m * 5^max(F,0) / 5^max(-F,0) * 2^(e2 + F). */
    proven_float_bigint_set_u64(&num, m);
    proven_float_bigint_set_u64(den, 1u);
    if (scale_exp10 > 0) {
        if (!proven_float_bigint_mul_pow5(&num, scale_exp10)) {
            return false;
        }
    } else if (scale_exp10 < 0) {
        if (!proven_float_bigint_mul_pow5(den, -scale_exp10)) {
            return false;
        }
    }

    twoexp = e2 + scale_exp10;
    if (twoexp > 0) {
        if (!proven_float_bigint_shl_bits(&num, twoexp)) {
            return false;
        }
    } else if (twoexp < 0) {
        if (!proven_float_bigint_shl_bits(den, -twoexp)) {
            return false;
        }
    }
    return proven_float_bigint_divmod(&num, den, quot, rem);
}

int proven_float_scaled_round_digits(double value, proven_i64 scale_exp10, char *out, proven_size_t out_cap) {
    proven_u64 bits = proven_float_bits_f64(value) & 0x7fffffffffffffffull;
    proven_u64 m = 0;
    proven_i64 e2 = 0;
    proven_float_bigint_t den;
    proven_float_bigint_t quot;
    proven_float_bigint_t rem;
    int cmp;
    proven_u64 q_low;

    proven_float_f64_to_scaled(bits, &m, &e2);
    if (m == 0u) {
        if (!out || out_cap == 0u) {
            return -1;
        }
        out[0] = '0';
        return 1;
    }

    if (!proven_float_scaled_divmod(m, e2, scale_exp10, &quot, &rem, &den)) {
        return -1;
    }

    /* Round half to even: compare 2*rem against den. */
    if (!proven_float_bigint_shl_bits(&rem, 1)) {
        return -1;
    }
    cmp = proven_float_bigint_cmp(&rem, &den);
    q_low = (quot.len != 0u) ? quot.limbs[0] : 0u;
    if (cmp > 0 || (cmp == 0 && (q_low & 1u) != 0u)) {
        if (!proven_float_bigint_add_small(&quot, 1u)) {
            return -1;
        }
    }

    return proven_float_bigint_to_decimal(&quot, out, out_cap);
}

/*
 * Rounds |value| to exactly sig_digits significant decimal digits (round half to
 * even) and writes those digits (most significant first, no point/sign) to out.
 * Sets *decimal_exp to the power of ten of the leading digit, i.e.
 * value ~= out[0].out[1..] x 10^(*decimal_exp). Returns sig_digits, or -1 on
 * overflow. value must be finite; zero yields all-zero digits with exponent 0.
 * Shared exact engine for the scientific formatter.
 */
int proven_float_scaled_round_sig_digits(double value, int sig_digits, char *out, proven_size_t out_cap,
                                         proven_i64 *decimal_exp) {
    proven_u64 bits = proven_float_bits_f64(value) & 0x7fffffffffffffffull;
    proven_u64 m = 0;
    proven_i64 e2 = 0;
    int bitlen;
    proven_i64 approxlog2;
    proven_i64 prod;
    proven_i64 k;
    int iter;
    int nd;

    /* Room for one digit more than asked: the division below writes sig + 1 digits
     * whenever the exponent's seed is one too low (10, 100, ...), not only on a rounding carry. */
    if (!out || !decimal_exp || sig_digits < 1 || out_cap < (proven_size_t)sig_digits + 1u) {
        return -1;
    }

    proven_float_f64_to_scaled(bits, &m, &e2);
    if (m == 0u) {
        int i;
        for (i = 0; i < sig_digits; ++i) {
            out[i] = '0';
        }
        *decimal_exp = 0;
        return sig_digits;
    }

    /* Seed floor(log10(|value|)) from the binary exponent (1233/4096 ~= log10(2)). */
    bitlen = 64 - proven_float_clz_u64(m);
    approxlog2 = e2 + (proven_i64)bitlen - 1;
    prod = approxlog2 * 1233;
    k = prod / 4096;
    if (prod < 0 && (prod % 4096) != 0) {
        k -= 1;
    }

    /*
     * One division at the estimated exponent, not two exact comparisons to settle it first
     * (each built a power of five as large as the division's). Q = floor(|value| *
     * 10^(sig - 1 - k)) says how good the estimate was: sig digits when 10^k <= |value| <
     * 10^(k+1); sig + 1 when k is one too low - then the extra digit and the remainder still
     * decide the rounding exactly, since floor(Q / 10) is floor(|value| * 10^(sig - 2 - k));
     * fewer than sig when k is too high, the one case that divides again. The seed is low by
     * at most one for |value| >= 1 and can be high by one below it.
     */
    for (iter = 0; iter < 6; ++iter) {
        proven_float_bigint_t den;
        proven_float_bigint_t quot;
        proven_float_bigint_t rem;
        bool up;
        int i;

        if (!proven_float_scaled_divmod(m, e2, (proven_i64)(sig_digits - 1) - k, &quot, &rem, &den)) {
            return -1;
        }
        if (quot.len == 0u) {
            k -= 1;
            continue;
        }
        nd = proven_float_bigint_to_decimal(&quot, out, out_cap);
        if (nd < 0) {
            return -1;
        }
        if (nd < sig_digits) {
            k -= (proven_i64)(sig_digits - nd);
            continue;
        }
        if (nd > sig_digits + 1) {
            k += (proven_i64)(nd - sig_digits - 1);
            continue;
        }
        if (nd == sig_digits) {
            /* Round half to even: 2*rem against den. */
            int cmp;
            if (!proven_float_bigint_shl_bits(&rem, 1)) {
                return -1;
            }
            cmp = proven_float_bigint_cmp(&rem, &den);
            up = cmp > 0 || (cmp == 0 && ((out[sig_digits - 1] - '0') & 1) != 0);
        } else {
            /* One digit too many: what is cut is (d + rem/den) / 10 of the last place kept. */
            const int d = out[sig_digits] - '0';
            up = d > 5 || (d == 5 && (rem.len != 0u || ((out[sig_digits - 1] - '0') & 1) != 0));
            k += 1;
        }
        if (up) {
            for (i = sig_digits - 1; i >= 0 && out[i] == '9'; --i) {
                out[i] = '0';
            }
            if (i >= 0) {
                out[i] = (char)(out[i] + 1);
            } else {
                /* 99...9 rounded up: 10^sig, which is "1" and sig - 1 zeros one place higher. */
                out[0] = '1';
                k += 1;
            }
        }
        *decimal_exp = k;
        return sig_digits;
    }
    return -1;
}

/*
 * Shortest round-trippable significant digits of |value| (Burger-Dybvig / Dragon4,
 * free-format, round-to-nearest-ties-to-even). Writes the digits (most significant
 * first, no sign/point) to out and sets *decimal_exp to the power of ten of the
 * leading digit. Returns the digit count or -1 on error/overflow. value must be
 * finite; zero yields "0" with exponent 0. Exact big-integer arithmetic, single
 * pass, no re-parsing.
 */

#if !PROVEN_FLOAT_DECIMAL_SMALL
/* ---- Grisu3 fast shortest path (Loitsch / double-conversion fast-dtoa) ---- */

typedef struct {
    proven_u64 f;
    int e;
} proven_diy_fp_t;

/* (x.f * y.f) high 64 bits, rounded; e = x.e + y.e + 64. */
static proven_diy_fp_t proven_diy_fp_mul(proven_diy_fp_t x, proven_diy_fp_t y) {
    proven_u128_parts_t p = proven_float_mul_u64_u64_to_u128(x.f, y.f);
    proven_diy_fp_t r;
    r.f = p.hi + (p.lo >> 63); /* round to nearest via bit 63 of the low half */
    r.e = x.e + y.e + 64;
    return r;
}

static proven_diy_fp_t proven_diy_fp_normalize(proven_diy_fp_t x) {
    int c = proven_float_clz_u64(x.f);
    if (c >= 64) {          /* x.f == 0: a left shift by the type width is UB.
                               Mirror the masked result (f stays 0) without it. */
        x.f = 0;
        x.e -= 64;
        return x;
    }
    x.f <<= c;
    x.e -= c;
    return x;
}

static void proven_grisu_biggest_power_ten(proven_u32 number, int number_bits,
                                           proven_u32 *power, int *exponent_plus_one) {
    static const proven_u32 small_powers[] = {
        0u, 1u, 10u, 100u, 1000u, 10000u, 100000u, 1000000u, 10000000u,
        100000000u, 1000000000u,
    };
    int guess = ((number_bits + 1) * 1233) >> 12;
    guess++;
    if (number < small_powers[guess]) {
        guess--;
    }
    *power = small_powers[guess];
    *exponent_plus_one = guess;
}

static bool proven_grisu_round_weed(char *buffer, int length, proven_u64 distance_too_high_w,
                                    proven_u64 unsafe_interval, proven_u64 rest,
                                    proven_u64 ten_kappa, proven_u64 unit) {
    proven_u64 small_distance = distance_too_high_w - unit;
    proven_u64 big_distance = distance_too_high_w + unit;

    while (rest < small_distance &&
           unsafe_interval - rest >= ten_kappa &&
           (rest + ten_kappa < small_distance ||
            small_distance - rest >= rest + ten_kappa - small_distance)) {
        buffer[length - 1]--;
        rest += ten_kappa;
    }
    if (rest < big_distance &&
        unsafe_interval - rest >= ten_kappa &&
        (rest + ten_kappa < big_distance ||
         big_distance - rest > rest + ten_kappa - big_distance)) {
        return false;
    }
    return (2u * unit <= rest) && (rest <= unsafe_interval - 4u * unit);
}

static bool proven_grisu_digit_gen(proven_diy_fp_t low, proven_diy_fp_t w, proven_diy_fp_t high,
                                   char *buffer, int *length, int *kappa) {
    proven_u64 unit = 1u;
    proven_diy_fp_t too_low = { low.f - unit, low.e };
    proven_diy_fp_t too_high = { high.f + unit, high.e };
    proven_u64 unsafe_interval = too_high.f - too_low.f;
    proven_diy_fp_t one = { (proven_u64)1 << (-w.e), w.e };
    proven_u32 integrals = (proven_u32)(too_high.f >> (-one.e));
    proven_u64 fractionals = too_high.f & (one.f - 1u);
    proven_u32 divisor;
    int divisor_exp_plus_one;
    proven_u64 dist = too_high.f - w.f;

    proven_grisu_biggest_power_ten(integrals, 64 - (-one.e), &divisor, &divisor_exp_plus_one);
    *kappa = divisor_exp_plus_one;
    *length = 0;
    while (*kappa > 0) {
        int digit = (int)(integrals / divisor);
        buffer[*length] = (char)('0' + digit);
        (*length)++;
        integrals %= divisor;
        (*kappa)--;
        {
            proven_u64 rest = ((proven_u64)integrals << (-one.e)) + fractionals;
            if (rest < unsafe_interval) {
                return proven_grisu_round_weed(buffer, *length, dist, unsafe_interval, rest,
                                               (proven_u64)divisor << (-one.e), unit);
            }
        }
        divisor /= 10u;
    }
    for (;;) {
        int digit;
        fractionals *= 10u;
        unit *= 10u;
        unsafe_interval *= 10u;
        digit = (int)(fractionals >> (-one.e));
        buffer[*length] = (char)('0' + digit);
        (*length)++;
        fractionals &= one.f - 1u;
        (*kappa)--;
        if (fractionals < unsafe_interval) {
            return proven_grisu_round_weed(buffer, *length, dist * unit, unsafe_interval,
                                           fractionals, one.f, unit);
        }
    }
}

/*
 * Grisu3 shortest digits for |value| = f * 2^e, with pow2_boundary = 2^(p-1) and
 * min_e the smallest exponent. Returns the digit count and sets *decimal_exp (the
 * power of ten of the leading digit), or -1 when Grisu3 cannot prove the result is
 * shortest (the caller then falls back to the exact Dragon4 path).
 */
static int proven_float_shortest_digits_grisu(proven_u64 f, proven_i64 e, proven_u64 pow2_boundary,
                                              proven_i64 min_e, char *out, proven_size_t out_cap,
                                              proven_i64 *decimal_exp) {
    proven_diy_fp_t v = { f, (int)e };
    proven_diy_fp_t w;
    proven_diy_fp_t m_plus;
    proven_diy_fp_t m_minus;
    proven_diy_fp_t ten_mk;
    proven_diy_fp_t scaled_w;
    proven_diy_fp_t scaled_mp;
    proven_diy_fp_t scaled_mm;
    bool lower_closer = (f == pow2_boundary) && (e != min_e);
    int min_exp;
    int kk;
    int index;
    int mk;
    int length = 0;
    int kappa = 0;
    char buf[24];

    if (out_cap < 19u) {
        return -1;
    }

    m_plus = proven_diy_fp_normalize((proven_diy_fp_t){ (v.f << 1) + 1u, v.e - 1 });
    if (lower_closer) {
        m_minus = (proven_diy_fp_t){ (v.f << 2) - 1u, v.e - 2 };
    } else {
        m_minus = (proven_diy_fp_t){ (v.f << 1) - 1u, v.e - 1 };
    }
    m_minus.f <<= (m_minus.e - m_plus.e);
    m_minus.e = m_plus.e;
    w = proven_diy_fp_normalize(v);

    min_exp = -60 - (m_plus.e + 64);
    {
        double dk = (double)(min_exp + 63) * 0.30102999566398114;
        kk = (int)dk;
        if ((double)kk < dk) {
            kk++;
        }
    }
    index = (348 + kk - 1) / (int)PROVEN_FLOAT_GRISU_DECIMAL_DISTANCE + 1;
    if (index < 0 || index >= (int)PROVEN_FLOAT_GRISU_POWER_COUNT) {
        return -1;
    }
    ten_mk.f = proven_float_grisu_powers[index].f;
    ten_mk.e = proven_float_grisu_powers[index].e;
    mk = proven_float_grisu_powers[index].k;

    scaled_w = proven_diy_fp_mul(w, ten_mk);
    scaled_mp = proven_diy_fp_mul(m_plus, ten_mk);
    scaled_mm = proven_diy_fp_mul(m_minus, ten_mk);

    if (!proven_grisu_digit_gen(scaled_mm, scaled_w, scaled_mp, buf, &length, &kappa)) {
        return -1;
    }
    if ((proven_size_t)length > out_cap) {
        return -1;
    }
    {
        int i;
        for (i = 0; i < length; ++i) {
            out[i] = buf[i];
        }
    }
    /* trailing-digit decimal exponent is (-mk + kappa); leading is + (length-1). */
    *decimal_exp = (proven_i64)(-mk + kappa) + (proven_i64)(length - 1);
    return length;
}
#endif /* !PROVEN_FLOAT_DECIMAL_SMALL */

static int proven_float_shortest_digits_core(proven_u64 f, proven_i64 e, proven_u64 pow2_boundary,
                                             proven_i64 min_e, char *out, proven_size_t out_cap,
                                             proven_i64 *decimal_exp) {
    proven_float_bigint_t R;
    proven_float_bigint_t S;
    proven_float_bigint_t mp;
    proven_float_bigint_t mm;
    proven_float_bigint_t tmp;
    proven_float_bigint_t q;
    proven_float_bigint_t rem;
    bool even;
    bool boundary_closer;
    int bitlen;
    proven_i64 fl2;
    proven_i64 prod;
    proven_i64 floorlog10;
    proven_i64 k;
    proven_size_t pos = 0;

    if (!out || !decimal_exp || out_cap == 0u) {
        return -1;
    }
    if (f == 0u) {
        out[0] = '0';
        *decimal_exp = 0;
        return 1;
    }

    even = (f & 1u) == 0u;
    boundary_closer = (f == pow2_boundary) && (e != min_e);

    /* Step 1: set up R, S, m+ (mp), m- (mm) as exact scaled boundaries. */
    proven_float_bigint_set_u64(&R, f);
    proven_float_bigint_set_u64(&S, 1u);
    proven_float_bigint_set_u64(&mp, 1u);
    proven_float_bigint_set_u64(&mm, 1u);
    if (e >= 0) {
        if (!boundary_closer) {
            if (!proven_float_bigint_shl_bits(&R, e + 1)) return -1;
            proven_float_bigint_set_u64(&S, 2u);
            if (!proven_float_bigint_shl_bits(&mp, e)) return -1;
            if (!proven_float_bigint_shl_bits(&mm, e)) return -1;
        } else {
            if (!proven_float_bigint_shl_bits(&R, e + 2)) return -1;
            proven_float_bigint_set_u64(&S, 4u);
            if (!proven_float_bigint_shl_bits(&mp, e + 1)) return -1;
            if (!proven_float_bigint_shl_bits(&mm, e)) return -1;
        }
    } else {
        if (!boundary_closer) {
            if (!proven_float_bigint_shl_bits(&R, 1)) return -1;
            if (!proven_float_bigint_shl_bits(&S, 1 - e)) return -1;
        } else {
            if (!proven_float_bigint_shl_bits(&R, 2)) return -1;
            if (!proven_float_bigint_shl_bits(&S, 2 - e)) return -1;
            proven_float_bigint_set_u64(&mp, 2u);
        }
    }

    /* Step 2: estimate k = ceil(log10(value)) (1233/4096 ~= log10(2)). */
    bitlen = 64 - proven_float_clz_u64(f);
    fl2 = e + (proven_i64)bitlen - 1;
    prod = fl2 * 1233;
    floorlog10 = (prod >= 0) ? (prod / 4096) : -(((-prod) + 4095) / 4096);
    k = floorlog10 + 1;

    /* Step 2b: scale by 10^k. */
    if (k >= 0) {
        if (!proven_float_bigint_mul_pow5(&S, k) || !proven_float_bigint_shl_bits(&S, k)) return -1;
    } else {
        proven_i64 nk = -k;
        if (!proven_float_bigint_mul_pow5(&R, nk) || !proven_float_bigint_shl_bits(&R, nk)) return -1;
        if (!proven_float_bigint_mul_pow5(&mp, nk) || !proven_float_bigint_shl_bits(&mp, nk)) return -1;
        if (!proven_float_bigint_mul_pow5(&mm, nk) || !proven_float_bigint_shl_bits(&mm, nk)) return -1;
    }

    /* Step 3: fix up the estimate so the first generated digit is correct. */
    proven_float_bigint_copy(&tmp, &R);
    if (!proven_float_bigint_add(&tmp, &mp)) return -1;
    {
        int c = proven_float_bigint_cmp(&tmp, &S);
        bool need = even ? (c >= 0) : (c > 0);
        if (need) {
            if (!proven_float_bigint_mul_u64(&S, 10u)) return -1;
            k += 1;
        }
    }

    /* Step 4: generate digits. Leading digit sits at 10^(k-1). */
    *decimal_exp = k - 1;
    for (;;) {
        proven_u64 d;
        bool low;
        bool high;
        int cl;
        int ch;

        if (!proven_float_bigint_mul_u64(&R, 10u) ||
            !proven_float_bigint_mul_u64(&mp, 10u) ||
            !proven_float_bigint_mul_u64(&mm, 10u)) {
            return -1;
        }
        if (!proven_float_bigint_divmod(&R, &S, &q, &rem)) return -1;
        d = (q.len != 0u) ? q.limbs[0] : 0u;
        proven_float_bigint_copy(&R, &rem);

        cl = proven_float_bigint_cmp(&R, &mm);
        low = even ? (cl <= 0) : (cl < 0);
        proven_float_bigint_copy(&tmp, &R);
        if (!proven_float_bigint_add(&tmp, &mp)) return -1;
        ch = proven_float_bigint_cmp(&tmp, &S);
        high = even ? (ch >= 0) : (ch > 0);

        if (!low && !high) {
            if (pos >= out_cap) return -1;
            out[pos++] = (char)('0' + (int)d);
            continue;
        }

        /* Terminal digit. */
        {
            proven_u64 dd;
            if (low && !high) {
                dd = d;
            } else if (high && !low) {
                dd = d + 1u;
            } else {
                /* both boundaries: round to nearer via 2*R vs S, ties to even. */
                int cc;
                proven_float_bigint_copy(&tmp, &R);
                if (!proven_float_bigint_shl_bits(&tmp, 1)) return -1;
                cc = proven_float_bigint_cmp(&tmp, &S);
                if (cc > 0) {
                    dd = d + 1u;
                } else if (cc < 0) {
                    dd = d;
                } else {
                    dd = d + (d & 1u);
                }
            }
            if (dd < 10u) {
                if (pos >= out_cap) return -1;
                out[pos++] = (char)('0' + (int)dd);
            } else {
                /* Carry: this digit becomes 0 and 1 propagates into the prefix. */
                proven_i64 j = (proven_i64)pos - 1;
                int carry = 1;
                if (pos >= out_cap) return -1;
                out[pos++] = '0';
                while (j >= 0 && carry) {
                    int nv = (out[j] - '0') + carry;
                    out[j] = (char)('0' + (nv % 10));
                    carry = nv / 10;
                    --j;
                }
                if (carry) {
                    out[0] = '1';
                    pos = 1u;
                    *decimal_exp += 1;
                }
            }
            break;
        }
    }

    /* Trim trailing zeros (a terminal carry can introduce them). */
    while (pos > 1u && out[pos - 1u] == '0') {
        --pos;
    }
    return (int)pos;
}

/*
 * A canonical shortest result has a nonzero leading digit. Some boundary values
 * just below a power of ten leave the digit generators (both Grisu3 and Dragon4)
 * with a spurious leading zero and a decimal exponent one too high, e.g. digits
 * "0999..." at exponent k instead of "999..." at k-1. The trailing digits are
 * the correct shortest digits; only the leading position is off. Strip the
 * leading zero(s) and lower the decimal exponent to canonicalize, leaving the
 * value, round-trip property, and minimal length intact.
 */
static int proven_float_normalize_shortest_digits(char *out, int length, proven_i64 *decimal_exp) {
    if (length <= 0) {
        return length;
    }
    while (length > 1 && out[0] == '0') {
        int i;
        for (i = 1; i < length; ++i) {
            out[i - 1] = out[i];
        }
        length--;
        *decimal_exp -= 1;
    }
    return length;
}

int proven_float_shortest_digits(double value, char *out, proven_size_t out_cap, proven_i64 *decimal_exp) {
    proven_u64 bits = proven_float_bits_f64(value) & 0x7fffffffffffffffull;
    proven_u64 f = 0;
    proven_i64 e = 0;
    int n;
    proven_float_f64_to_scaled(bits, &f, &e);
    /* boundary significand 2^52, minimum exponent -1074 for binary64. */
    {
#if PROVEN_FLOAT_DECIMAL_SMALL
        const int g = -1;
#else
        const int g = proven_float_shortest_digits_grisu(f, e, 1ull << 52, -1074, out, out_cap, decimal_exp);
#endif
        n = (g >= 0) ? g
                     : proven_float_shortest_digits_core(f, e, 1ull << 52, -1074, out, out_cap, decimal_exp);
    }
    if (n < 0) {
        return n;
    }
    return proven_float_normalize_shortest_digits(out, n, decimal_exp);
}

int proven_float_shortest_digits_f32(float value, char *out, proven_size_t out_cap, proven_i64 *decimal_exp) {
    proven_u32 bits = proven_float_bits_f32(value) & 0x7fffffffu;
    proven_u32 frac = bits & 0x007fffffu;
    proven_u32 exp = (bits >> 23) & 0xffu;
    proven_u64 f;
    proven_i64 e;
    int n;

    if (exp == 0u) {
        f = frac;        /* subnormal (or zero) */
        e = -149;
    } else {
        f = (1u << 23) | frac;
        e = (proven_i64)exp - 150;
    }
    /* boundary significand 2^23, minimum exponent -149 for binary32. */
    {
#if PROVEN_FLOAT_DECIMAL_SMALL
        const int g = -1;
#else
        const int g = proven_float_shortest_digits_grisu(f, e, 1u << 23, -149, out, out_cap, decimal_exp);
#endif
        n = (g >= 0) ? g
                     : proven_float_shortest_digits_core(f, e, 1u << 23, -149, out, out_cap, decimal_exp);
    }
    if (n < 0) {
        return n;
    }
    return proven_float_normalize_shortest_digits(out, n, decimal_exp);
}

bool proven_float_normalize_scientific(double *abs_v, int *sci_exp) {
    /* Defensive cap: comfortably above the decimal exponent range of double. */
    const int guard_limit = 400;
    int guard = guard_limit;

    while (*abs_v >= 1e256 && guard > 0) {
        *abs_v /= 1e256;
        *sci_exp += 256;
        guard--;
    }
    while (*abs_v >= 1e128 && guard > 0) {
        *abs_v /= 1e128;
        *sci_exp += 128;
        guard--;
    }
    while (*abs_v >= 1e64 && guard > 0) {
        *abs_v /= 1e64;
        *sci_exp += 64;
        guard--;
    }
    while (*abs_v >= 1e32 && guard > 0) {
        *abs_v /= 1e32;
        *sci_exp += 32;
        guard--;
    }
    while (*abs_v >= 1e16 && guard > 0) {
        *abs_v /= 1e16;
        *sci_exp += 16;
        guard--;
    }
    while (*abs_v >= 1e8 && guard > 0) {
        *abs_v /= 1e8;
        *sci_exp += 8;
        guard--;
    }
    while (*abs_v >= 1e4 && guard > 0) {
        *abs_v /= 1e4;
        *sci_exp += 4;
        guard--;
    }
    while (*abs_v >= 1e2 && guard > 0) {
        *abs_v /= 1e2;
        *sci_exp += 2;
        guard--;
    }
    while (*abs_v >= 10.0 && guard > 0) {
        *abs_v /= 10.0;
        (*sci_exp)++;
        guard--;
    }
    while (*abs_v > 0.0 && *abs_v < 1.0 && guard > 0) {
        *abs_v *= 1e256;
        *sci_exp -= 256;
        if (*abs_v >= 1.0) break;
        *abs_v *= 1e128;
        *sci_exp -= 128;
        if (*abs_v >= 1.0) break;
        *abs_v *= 1e64;
        *sci_exp -= 64;
        if (*abs_v >= 1.0) break;
        *abs_v *= 1e32;
        *sci_exp -= 32;
        if (*abs_v >= 1.0) break;
        *abs_v *= 1e16;
        *sci_exp -= 16;
        if (*abs_v >= 1.0) break;
        *abs_v *= 1e8;
        *sci_exp -= 8;
        if (*abs_v >= 1.0) break;
        *abs_v *= 1e4;
        *sci_exp -= 4;
        if (*abs_v >= 1.0) break;
        *abs_v *= 1e2;
        *sci_exp -= 2;
        if (*abs_v >= 1.0) break;
        *abs_v *= 10.0;
        *sci_exp -= 1;
    }
    while (*abs_v >= 10.0 && guard > 0) {
        *abs_v /= 10.0;
        (*sci_exp)++;
        guard--;
    }

    if (guard == 0) {
        return false;
    }

    return true;
}
