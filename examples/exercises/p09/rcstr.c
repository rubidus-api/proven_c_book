/* 참고 답안: rcstr --- 참조 계수를 단 문자열. 나눠 가질 때 retain,
   다 쓰면 release 하고, 마지막 release 가 블록을 푼다. */
#include <stdckdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct rcstr {
    size_t refs;
    char text[];                        /* 유연 배열 멤버 */
};

/* 새 문자열: 계수 1, 호출자가 그 하나를 소유한다 */
struct rcstr *rc_new(const char *s)
{
    size_t n = strlen(s), size;
    if (ckd_add(&size, sizeof(struct rcstr), n) || ckd_add(&size, size, 1))
        return nullptr;
    struct rcstr *r = malloc(size);
    if (!r)
        return nullptr;
    r->refs = 1;
    memcpy(r->text, s, n + 1);
    return r;
}

struct rcstr *rc_retain(struct rcstr *r) { r->refs++; return r; }

void rc_release(struct rcstr *r)
{
    if (r && --r->refs == 0)
        free(r);
}

int main(void)
{
    struct rcstr *a = rc_new("shared");
    if (!a)
        return 1;
    struct rcstr *b = rc_retain(a);     /* 둘째 소유자 */
    rc_release(a);                      /* b 가 아직 쥐고 있다 */
    printf("%s (refs %zu)\n", b->text, b->refs);
    rc_release(b);                      /* 여기서 풀린다 */
    return 0;
}
