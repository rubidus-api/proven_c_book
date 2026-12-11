/* Reference answer: insert, as a value, an allocator that fails from the nth
   call on, and raise n from 0 to pass every failure point once. Count live blocks
   and check that the count is 0 after each failure. */
#include <stdio.h>
#include <stdlib.h>

struct allocator {
    void *(*alloc)(void *ctx, size_t n);
    void  (*free)(void *ctx, void *p);
    void  *ctx;
};

struct budget { int left; int live; };              /* successes left, live blocks */
static void *b_alloc(void *ctx, size_t n)
{
    struct budget *b = ctx;
    if (b->left-- <= 0) return nullptr;             /* fails once the budget is spent */
    void *p = malloc(n);
    if (p) b->live++;
    return p;
}
static void b_free(void *ctx, void *p)
{
    struct budget *b = ctx;
    if (p) { b->live--; free(p); }
}

struct pair { int *x, *y; };

/* mark what is held, gather failures in one place, clean up in reverse */
[[nodiscard]] static bool pair_new(struct allocator a, struct pair *out)
{
    struct pair p = { 0 };
    bool ok = false;
    p.x = a.alloc(a.ctx, sizeof *p.x);
    if (p.x == nullptr) goto done;
    p.y = a.alloc(a.ctx, sizeof *p.y);
    if (p.y == nullptr) goto done;
    *out = p;                                      /* the one line where ownership passes */
    ok = true;
done:
    if (!ok) {
        a.free(a.ctx, p.y);
        a.free(a.ctx, p.x);
    }
    return ok;
}

int main(void)
{
    for (int n = 0; n <= 3; n++) {
        struct budget b = { .left = n };
        struct allocator a = { b_alloc, b_free, &b };
        struct pair p;
        bool ok = pair_new(a, &p);
        printf("budget %d: %-7s live blocks %d\n", n, ok ? "ok" : "failed", b.live);
        if (ok) { a.free(a.ctx, p.y); a.free(a.ctx, p.x); }
    }
    return 0;
}
