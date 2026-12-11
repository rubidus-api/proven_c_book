/* Reference answer: clamp --- write the precondition (lo <= hi) as an assert,
   and test the postcondition that the result is always within [lo, hi]. */
#include <assert.h>
#include <stdio.h>

int clamp(int x, int lo, int hi)
{
    assert(lo <= hi);                   /* precondition: the caller's duty */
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
        assert(0 <= r && r <= 10);      /* postcondition */
        printf("%d ", r);
    }
    printf("\n");
    return 0;
}
