/* 참고 답안: 정적 배열 위에 놓은 범프 아레나. 정렬에 맞춰 자리를 올리고, 남은
   자리가 모자라면 널을 돌려 거절하며, 리셋은 한꺼번에 되돌린다 --- 리셋 뒤에는
   앞서 내준 조각이 모두 무효다. */
#include <stdalign.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

struct arena { unsigned char *base; size_t cap, used; };

static void *arena_alloc(struct arena *a, size_t n, size_t align)
{
    size_t pad = (align - (size_t)(a->base + a->used) % align) % align;
    if (pad > a->cap - a->used || n > a->cap - a->used - pad)   /* 빼기로 견주어 넘침이 없다 */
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
    arena_reset(&a);                     /* name 과 d 는 이제 무효 */
    bool given = arena_alloc(&a, 48, 1) != nullptr;
    printf("after reset, 48 bytes: %s (used %zu)\n",
           given ? "given" : "refused", a.used);
    return 0;
}
