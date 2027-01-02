/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_INTERNAL_HEX_H
#define PROVEN_INTERNAL_HEX_H

#include "proven/types.h"

/* 0..15 for a hex digit of either case, or -1. */
static inline int proven_hex_digit(proven_byte_t c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

#endif /* PROVEN_INTERNAL_HEX_H */
