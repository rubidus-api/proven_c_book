/* SPDX-License-Identifier: MIT */
#include "fmt_internal.h"
#include "../../src/proven/proven_internal_memrange.h"
#include "../../platform/proven_sys_mem.h"

// =============================================================================
// Alias Patching Helpers
// =============================================================================

typedef struct {
    const proven_arg_t *final_args;
    proven_arg_t *heap_patched;
    proven_arg_t stack_patched[16];
    proven_size_t args_count;
    proven_allocator_t patch_alloc;
} proven_fmt_arg_patch_t;

static proven_err_t proven_fmt_arg_patch_prepare(
    proven_fmt_arg_patch_t *patch,
    const proven_arg_t *args,
    proven_size_t args_count,
    const proven_byte_t *old_ptr,
    proven_size_t old_cap,
    proven_allocator_t patch_alloc)
{
    patch->final_args = args;
    patch->heap_patched = NULL;
    patch->args_count = args_count;
    patch->patch_alloc = patch_alloc;

    bool will_need_patch = false;

    // To guarantee failure-atomicity, pre-allocate heap_patched before string reallocation if an alias is detected
    for (proven_size_t i = 0; i < args_count; i++) {
        if (args[i].type == PROVEN_ARG_STR_VIEW) {
            proven_bufref_t alias_ref = proven_bufref_capture(old_ptr, old_cap, args[i].value.str_view.ptr, args[i].value.str_view.size);
            if (alias_ref.valid) {
                will_need_patch = true;
                break;
            }
        }
    }

    if (will_need_patch && args_count > 16) {
        proven_size_t patch_bytes;
        if (PROVEN_CKD_MUL(&patch_bytes, (proven_size_t)args_count, sizeof(proven_arg_t))) {
            return PROVEN_ERR_OVERFLOW;
        }
        proven_result_mem_mut_t m = patch_alloc.alloc_fn(patch_alloc.ctx, patch_bytes, alignof(proven_arg_t));
        if (!PROVEN_IS_OK(m.err)) {
            return m.err;
        }
        patch->heap_patched = (proven_arg_t*)m.value.ptr;
    }

    return PROVEN_OK;
}

static proven_err_t proven_fmt_arg_patch_apply(
    proven_fmt_arg_patch_t *patch,
    const proven_arg_t *args,
    const proven_byte_t *old_ptr,
    proven_size_t old_cap,
    const proven_byte_t *new_ptr)
{
    patch->final_args = args;

    bool needs_patch = (old_ptr != NULL && old_ptr != new_ptr && patch->args_count > 0);
    if (!needs_patch) {
        return PROVEN_OK;
    }

    bool found_any_alias = false;
    for (proven_size_t i = 0; i < patch->args_count; i++) {
        if (args[i].type == PROVEN_ARG_STR_VIEW) {
            proven_bufref_t alias_ref = proven_bufref_capture(old_ptr, old_cap, args[i].value.str_view.ptr, args[i].value.str_view.size);
            if (alias_ref.valid) {
                found_any_alias = true;
                break;
            }
        }
    }

    if (found_any_alias) {
        if (patch->args_count > 16 && !patch->heap_patched) {
            return PROVEN_ERR_NOMEM;
        }

        proven_arg_t *patched_args = patch->heap_patched ? patch->heap_patched : patch->stack_patched;
        for (proven_size_t i = 0; i < patch->args_count; i++) {
            patched_args[i] = args[i];
            if (args[i].type == PROVEN_ARG_STR_VIEW) {
                proven_bufref_t alias_ref = proven_bufref_capture(old_ptr, old_cap, args[i].value.str_view.ptr, args[i].value.str_view.size);
                if (alias_ref.valid) {
                    patched_args[i].value.str_view.ptr = (const proven_byte_t *)proven_bufref_rebase_const(alias_ref, new_ptr);
                }
            }
        }
        patch->final_args = patched_args;
    }

    return PROVEN_OK;
}

static void proven_fmt_arg_patch_destroy(proven_fmt_arg_patch_t *patch) {
    if (patch->heap_patched && proven_alloc_is_valid(patch->patch_alloc)) {
        patch->patch_alloc.free_fn(patch->patch_alloc.ctx, patch->heap_patched);
        patch->heap_patched = NULL;
    }
}

// =============================================================================
// Entry Points
// =============================================================================

proven_fmt_result_t proven_u8str_fmt_v2_internal(proven_allocator_t alloc, proven_u8str_t *str, bool trunc, const char *fmt, proven_allocator_t scratch, const proven_arg_t *args, proven_size_t args_count) {
    if (!proven_alloc_is_valid(alloc)) return proven_fmt_fixed_internal(str, trunc, fmt, args, args_count);
    proven_fmt_result_t res = proven_fmt_validate_(str, fmt, args, args_count);
    if (res.err) return res;
    const proven_byte_t *old_ptr = str->internal.ptr;
    proven_size_t old_cap = str->internal.cap;
    proven_size_t old_len = str->internal.len;
    proven_fmt_arg_patch_t patch = {0};

    // Pass 1: Measure required length
    proven_fmt_ctx_t measure_ctx = {
        .str = str,
        .err = PROVEN_OK,
        .written = 0,
        .required = 0,
        .measure_only = true
    };
    proven_size_t max_idx = 0;
    proven_fmt_run_(&measure_ctx, fmt, args, args_count, &max_idx);
    if (!proven_is_ok(measure_ctx.err)) {
        res.err = measure_ctx.err;
        return res;
    }

    // Verification-oriented policy: detection of excess arguments
    proven_size_t expected_args;
    if (PROVEN_CKD_ADD(&expected_args, max_idx, 1)) {
        res.err = PROVEN_ERR_OVERFLOW;
        return res;
    }

    if (expected_args != args_count) {
        res.err = proven_fmt_arg_mismatch_(fmt, args_count);
        return res;
    }

    res.required = measure_ctx.required;

    // Growth logic
    {
        proven_size_t total_needed;
        if (PROVEN_CKD_ADD(&total_needed, str->internal.len, measure_ctx.required)) return (proven_fmt_result_t){.err = PROVEN_ERR_OVERFLOW};

        if (total_needed > str->internal.cap) {
            if (str->borrowed) return (proven_fmt_result_t){
                .err = PROVEN_ERR_OUT_OF_BOUNDS, .required = res.required
            };
            proven_size_t new_cap = str->internal.cap == 0 ? 16 : str->internal.cap;
            while (new_cap < total_needed) {
                if (PROVEN_CKD_MUL(&new_cap, new_cap, 2)) {
                    new_cap = total_needed;
                    break;
                }
            }
            proven_allocator_t patch_alloc = proven_alloc_is_valid(scratch) ? scratch : alloc;
            proven_err_t patch_err = proven_fmt_arg_patch_prepare(&patch, args, args_count, old_ptr, old_cap, patch_alloc);
            if (!PROVEN_IS_OK(patch_err)) {
                res.err = patch_err;
                return res;
            }

            proven_result_mem_mut_t new_mem = alloc.realloc_fn(alloc.ctx, str->internal.ptr, str->internal.cap, new_cap, PROVEN_DEFAULT_ALIGNMENT);
            if (!proven_is_ok(new_mem.err)) {
                proven_fmt_arg_patch_destroy(&patch);
                res.err = new_mem.err;
                return res;
            }
            str->internal.ptr = (proven_byte_t*)new_mem.value.ptr;
            str->internal.cap = new_cap;
        }
    }

    // Pass 2: Write
    proven_err_t apply_err = proven_fmt_arg_patch_apply(&patch, args, old_ptr, old_cap, str->internal.ptr);
    if (!PROVEN_IS_OK(apply_err)) {
        res.err = apply_err;
        proven_fmt_arg_patch_destroy(&patch);
        return res;
    }

    proven_fmt_ctx_t write_ctx = {
        .str = str,
        .err = PROVEN_OK,
        .written = 0,
        .required = 0,
        .measure_only = false
    };
    proven_size_t dummy_idx = 0;
    proven_fmt_run_(&write_ctx, fmt, patch.final_args, args_count, &dummy_idx);

    res.err = write_ctx.err;
    if (!proven_is_ok(res.err)) {
        str->internal.len = old_len;
    } else {
        res.written = write_ctx.written;
    }

    proven_fmt_arg_patch_destroy(&patch);

    // If we are in trunc mode and wasn't able to write all, signal OOB
    if (trunc && res.written < res.required) {
        res.err = PROVEN_ERR_OUT_OF_BOUNDS;
    }

    return res;
}
