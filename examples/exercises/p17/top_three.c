#include <stdio.h>

enum { KEEP = 3 };

/* a[0 .. n-1] is a heap with the SMALLEST at the top. */
void sink(int a[], int n)
{
    int i = 0;

    while (2 * i + 1 < n) {
        int child = 2 * i + 1;

        if (child + 1 < n && a[child + 1] < a[child]) {
            child++;
        }
        if (a[i] <= a[child]) {
            return;
        }
        int kept = a[i];
        a[i] = a[child];
        a[child] = kept;
        i = child;
    }
}

int main(void)
{
    const int values[] = { 12, 5, 40, 7, 33, 21, 8, 39 };
    int best[KEEP];

    for (int i = 0; i < KEEP; i++) {      /* the first three, smallest first */
        int at = i;

        for (; at > 0 && best[at - 1] > values[i]; at--) {
            best[at] = best[at - 1];
        }
        best[at] = values[i];
    }
    for (int i = KEEP; i < 8; i++) {
        if (values[i] > best[0]) {        /* better than the worst we keep */
            best[0] = values[i];
            sink(best, KEEP);
        }
    }
    printf("smallest of the three largest: %d\n", best[0]);
    printf("the others: %d %d\n", best[1], best[2]);
    return 0;
}
