/* Reference answer: vec --- a growing array of int. Double the capacity, guard
   the size calculation against overflow, and never lose the original block
   when realloc fails. */
#include <stdckdint.h>
#include <stdio.h>
#include <stdlib.h>

struct vec {
    int *data;          /* owned by the vec */
    size_t len, cap;
};

bool vec_push(struct vec *v, int x)
{
    if (v->len == v->cap) {
        size_t ncap = v->cap ? v->cap : 4, bytes;
        if (v->cap && ckd_mul(&ncap, v->cap, 2))
            return false;
        if (ckd_mul(&bytes, ncap, sizeof *v->data))
            return false;
        int *p = realloc(v->data, bytes);
        if (!p)
            return false;           /* v->data is still alive */
        v->data = p;
        v->cap = ncap;
    }
    v->data[v->len++] = x;
    return true;
}

void vec_free(struct vec *v)
{
    free(v->data);
    *v = (struct vec){ 0 };
}

int main(void)
{
    struct vec v = { 0 };
    for (int i = 0; i < 100; i++)
        if (!vec_push(&v, i * i)) {
            vec_free(&v);
            return 1;
        }
    printf("len %zu, cap %zu, last %d\n", v.len, v.cap, v.data[v.len - 1]);
    vec_free(&v);
    return 0;
}
