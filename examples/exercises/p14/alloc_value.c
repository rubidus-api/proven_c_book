/* 참고 답안: 할당자를 값으로 넘긴다. 함수 포인터 둘과 문맥 하나로 된
   구조체이고, 같은 dup_str 이 힙에서도, 고정 버퍼에서도 돈다. 만든 할당자로
   되돌린다. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct allocator {
    void *(*alloc)(void *ctx, size_t n);
    void  (*free)(void *ctx, void *p);
    void  *ctx;
};

static void *heap_alloc(void *ctx, size_t n) { (void)ctx; return malloc(n); }
static void  heap_free(void *ctx, void *p)   { (void)ctx; free(p); }

struct fixed { unsigned char buf[16]; size_t used; };   /* 되돌리지 않는 고정 버퍼 */
static void *fixed_alloc(void *ctx, size_t n)
{
    struct fixed *f = ctx;
    if (n > sizeof f->buf - f->used) return nullptr;
    void *p = f->buf + f->used;
    f->used += n;
    return p;
}
static void fixed_free(void *ctx, void *p) { (void)ctx; (void)p; }

[[nodiscard]] static char *dup_str(struct allocator a, const char *s)   /* 할당자가 인자에 있으니 기억을 잡는 함수다 */
{
    size_t n = strlen(s) + 1;
    char *p = a.alloc(a.ctx, n);
    if (p != nullptr) memcpy(p, s, n);
    return p;
}

int main(void)
{
    struct fixed f = { .used = 0 };
    struct allocator heap = { heap_alloc, heap_free, nullptr };
    struct allocator fix  = { fixed_alloc, fixed_free, &f };
    const char *words[] = { "alpha", "beta", "gamma-delta" };
    for (int i = 0; i < 3; i++) {
        char *h = dup_str(heap, words[i]);
        char *x = dup_str(fix, words[i]);
        printf("%-12s heap: %-12s fixed: %s\n", words[i], h ? h : "(null)",
               x ? x : "refused");
        heap.free(heap.ctx, h);
        fix.free(fix.ctx, x);
    }
    return 0;
}
