/* 참고 답안: lower_bound ---
   정렬된 배열에서 key 이상인 첫 자리. 불변식을 먼저 적는다. */
#include <stddef.h>
#include <stdio.h>

/* 불변식: a[0..lo) 는 모두 key 보다 작고, a[hi..n) 은 모두 key 이상이다.
   처음에는 lo = 0, hi = n 이라 두 구간이 비어 있어 참이다. */
size_t lower_bound(const int *a, size_t n, int key)
{
    size_t lo = 0, hi = n;
    while (lo < hi) {                   /* 줄어드는 양: hi - lo */
        size_t mid = lo + (hi - lo) / 2;   /* lo + hi 는 넘칠 수 있다 */
        if (a[mid] < key)
            lo = mid + 1;               /* a[mid] 까지 key 보다 작다 */
        else
            hi = mid;                   /* a[mid] 부터 key 이상이다 */
    }
    return lo;                          /* lo == hi: 두 구간이 맞닿은 자리 */
}

int main(void)
{
    int a[] = {1, 3, 3, 3, 8, 13};
    size_t n = sizeof a / sizeof a[0];
    int keys[] = {0, 1, 3, 4, 13, 99};
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++)
        printf("key %2d -> index %zu\n", keys[i], lower_bound(a, n, keys[i]));
    printf("empty -> index %zu\n", lower_bound(a, 0, 5));
    return 0;
}
