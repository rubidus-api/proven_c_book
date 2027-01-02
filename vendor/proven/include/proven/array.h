/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_ARRAY_H
#define PROVEN_ARRAY_H

#include <stdalign.h>
#include "proven/types.h"
#include "proven/error.h"
#include "proven/allocator.h"
#include "proven/align.h"

/**
 * @file array.h
 * @brief Dynamic array implementation with bounds checks and contiguous memory locality.
 */

typedef struct {
    proven_allocator_t alloc;    // Allocator trait driving memory decisions
    proven_byte_t *data;         // Backing memory slice representing physical capacity space
    proven_size_t len;           // The current active element count
    proven_size_t cap;           // The capacity in elements
    proven_size_t elem_size;     // Size of a single element (e.g., sizeof(int))
    proven_size_t align;         // The alignment boundary mandated by the stored type
} proven_array_t;

typedef struct {
    proven_err_t err;
    proven_array_t value;
} proven_result_array_t;

// -------------------------------------------------------------
// Type-Agnostic Core C API
// -------------------------------------------------------------

[[nodiscard]] proven_result_array_t proven_array_create(proven_allocator_t alloc, proven_size_t init_cap, proven_size_t elem_size, proven_size_t align);

/**
 * @brief Validates the structural integrity of the public array fields.
 */
[[nodiscard]] bool proven_array_is_valid(const proven_array_t *arr);

/**
 * @brief Pre-allocates memory for the array to reach at least `new_cap` capacity.
 * Useful when working with arena allocators to prevent dead storage from reallocations.
 */
[[nodiscard]] proven_err_t proven_array_reserve(proven_array_t *arr, proven_size_t new_cap);

[[nodiscard]] proven_err_t proven_array_push(proven_array_t *arr, const void *element);

[[nodiscard]] proven_err_t proven_array_pop(proven_array_t *arr, void *out_element);

/**
 * @brief Pop the last element only if `arr->elem_size == expected_elem_size`.
 *
 * Refuses with PROVEN_ERR_INVALID_ARG before modifying `arr->len` or writing to `out_element`
 * when the element size does not match.
 */
[[nodiscard]] proven_err_t proven_array_pop_sized(proven_array_t *arr, proven_size_t expected_elem_size, void *out_element);

/**
 * @brief A pointer into the container's storage. It dies the next time the container grows.
 *
 * @warning The returned pointer is INVALIDATED by any operation that may reallocate -
 *          push, reserve, set, append, an insert that triggers a rehash. Using it
 *          afterwards is a use-after-free, and the sanitizers will say so. Hold the index
 *          or the key, not the pointer, across a mutation.
 */
[[nodiscard]] void* proven_array_get_mut(proven_array_t *arr, proven_size_t index);
[[nodiscard]] const void* proven_array_get(const proven_array_t *arr, proven_size_t index);

void proven_array_destroy(proven_array_t *arr);

/* ---- Editing in place (RFC-0009 X-002) ----------------------------------------------------
 * Every function below refuses an invalid array with PROVEN_ERR_INVALID_ARG and an index past
 * the end with PROVEN_ERR_OUT_OF_BOUNDS, and changes nothing when it fails. The ones that may
 * grow the array (insert, extend) invalidate pointers into it, like push. */

/** @brief Remove every element; the capacity stays. A no-op on an invalid array. */
void proven_array_clear(proven_array_t *arr);

/** @brief Shorten to `new_len` elements. Longer than the current length is OUT_OF_BOUNDS. */
[[nodiscard]] proven_err_t proven_array_truncate(proven_array_t *arr, proven_size_t new_len);

/**
 * @brief Insert one element at `index` (0..len), moving the rest up. O(len - index).
 * `element` may point into the array itself.
 */
[[nodiscard]] proven_err_t proven_array_insert(proven_array_t *arr, proven_size_t index, const void *element);

/**
 * @brief Remove the element at `index`, moving the rest down; order is kept. O(len - index).
 * @param out_element receives the removed element; may be NULL.
 */
[[nodiscard]] proven_err_t proven_array_remove_at(proven_array_t *arr, proven_size_t index, void *out_element);

/**
 * @brief Remove the element at `index` by moving the last one into its place. O(1); order is
 *        not kept.
 * @param out_element receives the removed element; may be NULL.
 */
[[nodiscard]] proven_err_t proven_array_swap_remove(proven_array_t *arr, proven_size_t index, void *out_element);

/**
 * @brief Append `count` elements from `elements` in one step - one reallocation at most.
 *
 * `elements` may be the array's own elements (doubling an array by extending it with itself
 * works). A range that only partly overlaps the array's storage is INVALID_ARG.
 */
[[nodiscard]] proven_err_t proven_array_extend(proven_array_t *arr, const void *elements, proven_size_t count);

// -------------------------------------------------------------
// Type-Safe Strict Macro Wrappers
// -------------------------------------------------------------

/**
 * @brief Initializes a generic proven array with type-safe size and alignment deduction.
 */
#define PROVEN_ARRAY_INIT(alloc, type, init_cap) \
    proven_array_create((alloc), (init_cap), sizeof(type), alignof(type))

/**
 * @brief Pushes an element into the dynamic array, creating a temporary block to securely capture rvalues.
 */
#define PROVEN_ARRAY_PUSH(arr_ptr, type, value) \
    proven_array_push((arr_ptr), (type[]){(value)})

/**
 * @brief Pops the last element into a writable `type *` (or NULL to discard).
 *
 * Checks at compile time that `out_ptr` is a writable `type *` or a null pointer constant
 * (`NULL`, `0`, `nullptr`), evaluating `arr_ptr` and `out_ptr` once, and checks at run time
 * that `arr->elem_size == sizeof(type)` before mutating length or writing to `out_ptr`
 * (`PROVEN_ERR_INVALID_ARG` on mismatch). Because `proven_array_t` erases the element type
 * after creation, distinct types with the same `sizeof` cannot be told apart by the size
 * check alone.
 */
#define PROVEN_ARRAY_POP(arr_ptr, type, out_ptr) \
    ((void)sizeof(_Generic(1 ? (type *)0 : (out_ptr), type *: 0)), \
     proven_array_pop_sized((arr_ptr), sizeof(type), (out_ptr)))

/**
 * @brief Retrieves a typed pointer to an element in the array.
 */
#define PROVEN_ARRAY_GET(arr_ptr, type, index) \
    ((const type*)proven_array_get((arr_ptr), (index)))

/**
 * @brief Retrieves a typed mutable pointer to an element in the array.
 */
#define PROVEN_ARRAY_GET_MUT(arr_ptr, type, index) \
    ((type*)proven_array_get_mut((arr_ptr), (index)))

/**
 * @brief Cleans up internal structures delegating array data memory returns back through the contextual VTable alloc.
 */
#define PROVEN_ARRAY_DESTROY(arr_ptr) \
    proven_array_destroy(arr_ptr)

#endif /* PROVEN_ARRAY_H */
