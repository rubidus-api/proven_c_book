#include <stdio.h>

int main(void)
{
    int a[5] = {3, 9, 4, 9, 1};
    int best = a[0];
    int second = 0;
    bool have_second = false;

    for (int i = 1; i < 5; i++) {
        if (a[i] > best) {
            second = best;
            have_second = true;
            best = a[i];
        } else if (a[i] < best && (!have_second || a[i] > second)) {
            second = a[i];
            have_second = true;
        }
    }
    if (have_second) {
        printf("Second: %d\n", second);
    } else {
        printf("All the same.\n");
    }
    return 0;
}
