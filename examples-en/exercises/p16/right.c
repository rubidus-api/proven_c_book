#include <stdio.h>

int main(void)
{
    int height = 4;

    for (int row = 1; row <= height; row++) {
        for (int i = 0; i < height - row; i++) {
            printf(" ");
        }
        for (int i = 0; i < row; i++) {
            printf("*");
        }
        printf("\n");
    }
    return 0;
}
