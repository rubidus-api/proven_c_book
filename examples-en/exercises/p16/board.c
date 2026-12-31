#include <stdio.h>

int main(void)
{
    for (int row = 1; row <= 8; row++) {
        for (int col = 1; col <= 8; col++) {
            if ((row + col) % 2 == 0) {
                printf("#");
            } else {
                printf(".");
            }
        }
        printf("\n");
    }
    return 0;
}
