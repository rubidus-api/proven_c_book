#include <stdio.h>

int main(void)
{
    int height = 4;

    for (int row = 1; row <= height; row++) {
        for (int i = 0; i < height - row; i++) {
            printf(" ");
        }
        for (int i = 0; i < 2 * row - 1; i++) {
            printf("*");
        }
        printf("\n");
    }
    return 0;
}
