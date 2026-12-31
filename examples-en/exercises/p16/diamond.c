#include <stdio.h>

int main(void)
{
    int half = 3;

    for (int row = 1; row <= half; row++) {
        for (int i = 0; i < half - row; i++) {
            printf(" ");
        }
        for (int i = 0; i < 2 * row - 1; i++) {
            printf("*");
        }
        printf("\n");
    }
    for (int row = half - 1; row >= 1; row--) {
        for (int i = 0; i < half - row; i++) {
            printf(" ");
        }
        for (int i = 0; i < 2 * row - 1; i++) {
            printf("*");
        }
        printf("\n");
    }
    return 0;
}
