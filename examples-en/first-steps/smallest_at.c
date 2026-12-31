#include <stdio.h>

int main(void)
{
    int a[5] = {4, 9, 2, 7, 1};
    int smallest_at = 0;

    for (int i = 1; i < 5; i++) {
        if (a[i] < a[smallest_at]) {
            smallest_at = i;
        }
    }
    printf("Smallest: %d, in place %d\n", a[smallest_at], smallest_at);
    return 0;
}
