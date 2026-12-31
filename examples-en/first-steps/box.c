#include <stdio.h>

int main(void)
{
    int height = 4;
    int width = 7;

    for (int row = 1; row <= height; row++) {
        for (int col = 1; col <= width; col++) {
            if (row == 1 || row == height || col == 1 || col == width) {
                printf("*");
            } else {
                printf(" ");
            }
        }
        printf("\n");
    }
    return 0;
}
