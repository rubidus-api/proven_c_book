/* Reference answer: pass the allocator as a value. It is a struct of two
   function pointers and one context, and the same dup_str runs on the heap and on
   a fixed buffer. Give back with the allocator that made it. */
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

struct fixed { unsigned char buf[16]; size_t used; };   /* a fixed buffer that never gives back */
static void *fixed_alloc(void *ctx, size_t n)
{
    struct fixed *f = ctx;
    if (n > sizeof f->buf - f->used) return nullptr;
    void *p = f->buf + f->used;
    f->used += n;
    return p;
}
static void fixed_free(void *ctx, void *p) { (void)ctx; (void)p; }

[[nodiscard]] static char *dup_str(struct allocator a, const char *s)   /* it takes an allocator, so it may take memory */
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
