/* Reference answer: lower_bound ---
   the first place in a sorted array not less than key. Write the invariant first. */
#include <stddef.h>
#include <stdio.h>

/* Invariant: everything in a[0..lo) is less than key,
   and everything in a[hi..n) is at least key.
   At the start lo = 0 and hi = n, so both ranges are empty and it holds. */
size_t lower_bound(const int *a, size_t n, int key)
{
    size_t lo = 0, hi = n;
    while (lo < hi) {                   /* the quantity that shrinks: hi - lo */
        size_t mid = lo + (hi - lo) / 2;   /* lo + hi can overflow */
        if (a[mid] < key)
            lo = mid + 1;               /* up to a[mid], less than key */
        else
            hi = mid;                   /* from a[mid] on, at least key */
    }
    return lo;                          /* lo == hi: where the two ranges meet */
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
