/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_TEXT_RESULT_H
#define PROVEN_TEXT_RESULT_H

#include "proven/u8str.h"

typedef struct {
    proven_err_t err;
    proven_i64 val;
} proven_result_i64_t;

typedef struct {
    proven_err_t err;
    proven_u64 val;
} proven_result_u64_t;

typedef struct {
    proven_err_t err;
    double val;
} proven_result_f64_t;

typedef struct {
    proven_err_t err;
    proven_u8str_view_t val;
} proven_result_u8str_view_t;

#endif /* PROVEN_TEXT_RESULT_H */
