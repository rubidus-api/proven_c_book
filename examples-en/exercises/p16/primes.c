#include <stdio.h>

int main(void)
{
    for (int n = 2; n <= 50; n++) {
        bool divided = false;

        for (int d = 2; d < n; d++) {
            if (n % d == 0) {
                divided = true;
                break;
            }
        }
        if (!divided) {
            printf("%d ", n);
        }
    }
    printf("\n");
    return 0;
}
