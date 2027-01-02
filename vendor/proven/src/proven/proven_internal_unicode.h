/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_INTERNAL_UNICODE_H
#define PROVEN_INTERNAL_UNICODE_H

/* The normalization data of unicode_norm.c, for proven_locale's collation too: one copy of the tables. Not
 * public API. */

#include "proven/types.h"

/* The canonical combining class of cp; 0 for a starter and for what is not a character. */
unsigned proven_uni_ccc_(proven_u32 cp);

/* The full canonical decomposition of cp into d, Hangul syllables included: how many code points (at most
 * four), or 0 when it has none. */
unsigned proven_uni_decompose_(proven_u32 cp, proven_u32 d[4]);

#endif
