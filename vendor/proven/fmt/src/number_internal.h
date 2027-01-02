/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_NUMBER_INTERNAL_H
#define PROVEN_NUMBER_INTERNAL_H

#include "proven/numfmt.h"

proven_err_t proven_localize(const proven_numfmt_t *f, const char *a, proven_size_t n, proven_mem_mut_t out, proven_size_t *written);
proven_size_t proven_delocalize(const proven_numfmt_t *f, proven_u8str_view_t s, bool frac_ok, char *buf, proven_size_t cap, proven_size_t *taken);

#endif /* PROVEN_NUMBER_INTERNAL_H */
