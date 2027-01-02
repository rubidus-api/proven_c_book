/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_INTEGER_H
#define PROVEN_INTEGER_H

#include "proven/memory.h"

/* Complete ASCII tokens. No allocation, whitespace, trailing NUL or partial writes.
 * On error put leaves the bytes unchanged and sets *written to zero.
 * On error get leaves *out unchanged. Result storage must not alias the view. */
[[nodiscard]] proven_err_t proven_put_u32(proven_mem_mut_t dst, proven_u32 value, proven_size_t *written);
[[nodiscard]] proven_err_t proven_put_i32(proven_mem_mut_t dst, proven_i32 value, proven_size_t *written);
[[nodiscard]] proven_err_t proven_get_u32(proven_mem_view_t token, proven_u32 *out);
[[nodiscard]] proven_err_t proven_get_i32(proven_mem_view_t token, proven_i32 *out);

#endif /* PROVEN_INTEGER_H */
