#include <stdio.h>

int main(void)
{
    int temps[5] = {-3, -8, -1, -5, -4};
    int best = temps[0];

    for (int i = 1; i < 5; i++) {
        if (temps[i] > best) {
            best = temps[i];
        }
    }
    printf("Highest: %d\n", best);
    return 0;
}
