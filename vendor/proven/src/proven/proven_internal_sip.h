/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_INTERNAL_SIP_H
#define PROVEN_INTERNAL_SIP_H

/* The SipHash round and its little-endian load: hash.c runs 2-4 with them, map.c 1-3. */
#include "proven/types.h"

static inline proven_u64 proven_sip_rotl(proven_u64 x, int b) { return (x << b) | (x >> (64 - b)); }

static inline proven_u64 proven_sip_load64(const proven_byte_t *p) {
    proven_u64 v = 0;
    for (int i = 7; i >= 0; --i) v = (v << 8) | p[i];
    return v;
}

#define PROVEN_SIP_ROUND(a, b, c, d) do {                                                   \
        (a) += (b); (b) = proven_sip_rotl(b, 13); (b) ^= (a); (a) = proven_sip_rotl(a, 32); \
        (c) += (d); (d) = proven_sip_rotl(d, 16); (d) ^= (c);                               \
        (a) += (d); (d) = proven_sip_rotl(d, 21); (d) ^= (a);                               \
        (c) += (b); (b) = proven_sip_rotl(b, 17); (b) ^= (c); (c) = proven_sip_rotl(c, 32); \
    } while (0)

#endif /* PROVEN_INTERNAL_SIP_H */
