/* Reference answer: a bump arena laid over a static array. It rounds the
   position up for alignment, refuses with null when the room left is too small,
   and reset takes everything back at once --- after a reset every piece handed
   out earlier is invalid. */
#include <stdalign.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

struct arena { unsigned char *base; size_t cap, used; };

static void *arena_alloc(struct arena *a, size_t n, size_t align)
{
    size_t pad = (align - (size_t)(a->base + a->used) % align) % align;
    if (pad > a->cap - a->used || n > a->cap - a->used - pad)   /* compared by subtraction, so no overflow */
        return nullptr;
    void *p = a->base + a->used + pad;
    a->used += pad + n;
    return p;
}
static void arena_reset(struct arena *a) { a->used = 0; }

int main(void)
{
    alignas(max_align_t) static unsigned char mem[64];
    struct arena a = { mem, sizeof mem, 0 };
    char *name = arena_alloc(&a, 6, 1);
    double *d = arena_alloc(&a, sizeof *d, alignof(double));
    if (name == nullptr || d == nullptr) return 1;
    strcpy(name, "alice");
    *d = 2.5;
    size_t off = (size_t)((unsigned char *)d - mem);
    bool aligned = off % alignof(double) == 0;
    printf("name at +%td, double at +%zu (aligned %s), used %zu\n",
           (unsigned char *)name - mem, off, aligned ? "yes" : "no", a.used);
    printf("48 more bytes: %s\n", arena_alloc(&a, 48, 1) ? "given" : "refused");
    arena_reset(&a);                     /* name and d are now invalid */
    bool given = arena_alloc(&a, 48, 1) != nullptr;
    printf("after reset, 48 bytes: %s (used %zu)\n",
           given ? "given" : "refused", a.used);
    return 0;
}
