/* 참고 답안: n 번째 호출부터 실패하는 할당자를 값으로 끼워 넣고, n 을 0 부터
   올리며 모든 실패 지점을 한 번씩 지난다. 살아 있는 블록 수를 세어, 실패한
   뒤에도 0 인지 확인한다. */
#include <stdio.h>
#include <stdlib.h>

struct allocator {
    void *(*alloc)(void *ctx, size_t n);
    void  (*free)(void *ctx, void *p);
    void  *ctx;
};

struct budget { int left; int live; };              /* 남은 성공 횟수, 살아 있는 블록 */
static void *b_alloc(void *ctx, size_t n)
{
    struct budget *b = ctx;
    if (b->left-- <= 0) return nullptr;             /* 예산이 다하면 반드시 실패 */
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

/* 만든 것을 깃발로 표시하고, 실패하면 한 자리에 모여 거꾸로 정리한다 */
[[nodiscard]] static bool pair_new(struct allocator a, struct pair *out)
{
    struct pair p = { 0 };
    bool ok = false;
    p.x = a.alloc(a.ctx, sizeof *p.x);
    if (p.x == nullptr) goto done;
    p.y = a.alloc(a.ctx, sizeof *p.y);
    if (p.y == nullptr) goto done;
    *out = p;                                      /* 소유가 넘어가는 한 줄 */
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
