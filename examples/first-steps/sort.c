#include <stdio.h>

int main(void)
{
    int a[5] = {4, 9, 2, 7, 1};

    for (int start = 0; start < 4; start++) {
        int smallest_at = start;

        for (int i = start + 1; i < 5; i++) {
            if (a[i] < a[smallest_at]) {
                smallest_at = i;
            }
        }
        int kept = a[start];
        a[start] = a[smallest_at];
        a[smallest_at] = kept;

        for (int i = 0; i < 5; i++) {
            printf("%d ", a[i]);
        }
        printf("\n");
    }
    return 0;
}
