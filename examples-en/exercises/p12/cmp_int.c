/* Reference answer: cmp_int ---
   a qsort comparator. It compares instead of subtracting,
   so INT_MIN and INT_MAX do not overflow. */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

int cmp_int(const void *a, const void *b)
{
    int x = *(const int *)a;
    int y = *(const int *)b;
    return (x > y) - (x < y);               /* -1, 0, 1 --- no subtraction */
}

int main(void)
{
    int v[] = {INT_MIN, 1, INT_MAX, -5, 0};
    size_t n = sizeof v / sizeof v[0];
    qsort(v, n, sizeof v[0], cmp_int);
    for (size_t i = 0; i < n; i++)
        printf("%d ", v[i]);
    printf("\n");
    return 0;
}
