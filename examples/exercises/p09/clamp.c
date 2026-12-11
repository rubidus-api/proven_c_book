/* 참고 답안: clamp --- 전제(lo <= hi)는 assert 로 적고, 결과는 언제나
   [lo, hi] 안이라는 사후조건을 시험한다. */
#include <assert.h>
#include <stdio.h>

int clamp(int x, int lo, int hi)
{
    assert(lo <= hi);                   /* 전제: 호출자의 책임 */
    if (x < lo)
        return lo;
    if (x > hi)
        return hi;
    return x;
}

int main(void)
{
    const int xs[] = { -5, 0, 7, 10, 99 };
    for (size_t i = 0; i < sizeof xs / sizeof xs[0]; i++) {
        int r = clamp(xs[i], 0, 10);
        assert(0 <= r && r <= 10);      /* 사후조건 */
        printf("%d ", r);
    }
    printf("\n");
    return 0;
}
