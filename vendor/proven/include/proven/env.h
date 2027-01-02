/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_ENV_H
#define PROVEN_ENV_H

#include "proven/u8str.h"

// -----------------------------------------------------------------------------
// Environment Variables
// -----------------------------------------------------------------------------

/**
 * @brief Fetches an environment variable by name.
 * @param alloc The allocator to securely hold the resulting string.
 * @param key The environment variable name view.
 * @return An error if not found, or a dynamically allocated string containing the value.
 *
 * @note PROVEN_ERR_NOT_FOUND when the variable is not set. A variable set to the empty string
 *       is PROVEN_OK with an empty string, on every platform.
 * @note PROVEN_ERR_INVALID_ENCODING when the value is not valid text: bytes that are not
 *       UTF-8 on POSIX, a lone surrogate on Windows. Nothing is substituted - the strict rule
 *       of the rest of the library. A program that must pass such a value through untouched
 *       has to read it with the platform's own call.
 */
[[nodiscard]] proven_result_u8str_t proven_env_get(proven_allocator_t alloc, proven_u8str_view_t key);

#endif /* PROVEN_ENV_H */
