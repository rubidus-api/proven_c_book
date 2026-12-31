#include <stdio.h>

int main(void)
{
    int temps[5] = {-3, -8, -1, -5, -4};
    int total = 0;

    for (int i = 0; i < 5; i++) {
        printf("Day %d: %d\n", i + 1, temps[i]);
        total += temps[i];
    }
    printf("Total: %d\n", total);
    return 0;
}
