/* SPDX-License-Identifier: MIT */
#include "proven/env.h"
#include "proven/utf.h"
#include "../../platform/proven_sys_env.h"
#include "../../platform/proven_sys_mem.h"

proven_result_u8str_t proven_env_get(proven_allocator_t alloc, proven_u8str_view_t key) {
    if (key.size > 0 && !key.ptr) {
        return (proven_result_u8str_t){ .err = PROVEN_ERR_INVALID_ARG };
    }
    if (key.size == 0) {
        return (proven_result_u8str_t){ .err = PROVEN_ERR_INVALID_ARG };
    }
    // Reject interior NUL for safety
    for (size_t i = 0; i < key.size; ++i) {
        if (key.ptr[i] == 0) return (proven_result_u8str_t){ .err = PROVEN_ERR_INVALID_ARG };
    }

    proven_size_t key_cap;
    if (PROVEN_CKD_ADD(&key_cap, key.size, 1u)) {
        return (proven_result_u8str_t){ .err = PROVEN_ERR_OVERFLOW };
    }

    char key_stack[256];
    char *key_cstr = key_stack;
    bool key_is_allocated = false;
    if (key_cap > sizeof(key_stack)) {
        if (!proven_alloc_is_valid(alloc)) {
            return (proven_result_u8str_t){ .err = PROVEN_ERR_INVALID_ARG };
        }
        proven_result_mem_mut_t key_mem = alloc.alloc_fn(alloc.ctx, key_cap, 1);
        if (!proven_is_ok(key_mem.err)) {
            return (proven_result_u8str_t){ .err = key_mem.err };
        }
        key_cstr = (char*)key_mem.value.ptr;
        key_is_allocated = true;
    }

    // Ensure null-terminated compatibility for PAL Layer
    for (size_t i = 0; i < key.size; ++i) {
        key_cstr[i] = (char)key.ptr[i];
    }
    key_cstr[key.size] = '\0';

    char val_buf[4096];
    size_t val_len = 0;
    proven_result_u8str_t result = {0};

    proven_err_t pal_err = proven_sys_env_get(key_cstr, val_buf, sizeof(val_buf), &val_len);

    if (pal_err == PROVEN_OK) {
        result = proven_u8str_create(alloc, val_len);
        if (!proven_is_ok(result.err)) goto cleanup_key;

        proven_err_t app_err = proven_u8str_append_grow(alloc, &result.value, (proven_u8str_view_t){.ptr = (const proven_byte_t*)val_buf, .size = val_len});
        if (!proven_is_ok(app_err)) {
            proven_u8str_destroy(alloc, &result.value);
            result = (proven_result_u8str_t){ .err = app_err };
        }
    } else if (pal_err == PROVEN_ERR_OUT_OF_BOUNDS) {
        // Large environment variable, dynamic allocation needed
        proven_size_t val_cap;
        if (PROVEN_CKD_ADD(&val_cap, val_len, 1u)) {
            result = (proven_result_u8str_t){ .err = PROVEN_ERR_OVERFLOW };
            goto cleanup_key;
        }
        if (!proven_alloc_is_valid(alloc)) {
            result = (proven_result_u8str_t){ .err = PROVEN_ERR_INVALID_ARG };
            goto cleanup_key;
        }
        proven_result_mem_mut_t alloc_res = alloc.alloc_fn(alloc.ctx, val_cap, 1);
        if (!proven_is_ok(alloc_res.err)) {
            result = (proven_result_u8str_t){ .err = alloc_res.err };
            goto cleanup_key;
        }

        char *big_buf = (char*)alloc_res.value.ptr;
        pal_err = proven_sys_env_get(key_cstr, big_buf, val_cap, &val_len);

        if (pal_err != PROVEN_OK) {
            alloc.free_fn(alloc.ctx, big_buf);
            result = (proven_result_u8str_t){ .err = pal_err };
            goto cleanup_key;
        }

        result = proven_u8str_create(alloc, val_len);
        if (!proven_is_ok(result.err)) {
            alloc.free_fn(alloc.ctx, big_buf);
            goto cleanup_key;
        }

        proven_err_t app_err = proven_u8str_append_grow(alloc, &result.value, (proven_u8str_view_t){.ptr = (const proven_byte_t*)big_buf, .size = val_len});
        alloc.free_fn(alloc.ctx, big_buf);

        if (!proven_is_ok(app_err)) {
            proven_u8str_destroy(alloc, &result.value);
            result = (proven_result_u8str_t){ .err = app_err };
        }
    } else {
        result = (proven_result_u8str_t){ .err = pal_err };
    }

    /* Strict text (B-039, RFC-0009 D-003): a value that is not UTF-8 is an error, on POSIX
     * as on Windows, where the PAL already refuses a lone surrogate. getenv hands back
     * whatever bytes were put there. */
    if (proven_is_ok(result.err) &&
        proven_utf8_to_utf16_size(proven_u8str_as_view(&result.value)).err != PROVEN_OK) {
        proven_u8str_destroy(alloc, &result.value);
        result = (proven_result_u8str_t){ .err = PROVEN_ERR_INVALID_ENCODING };
    }

cleanup_key:
    if (key_is_allocated) {
        alloc.free_fn(alloc.ctx, key_cstr);
    }
    return result;
}
