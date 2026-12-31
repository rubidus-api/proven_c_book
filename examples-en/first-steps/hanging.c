#include <stdio.h>

int main(void)
{
    int height = 4;

    for (int row = 1; row <= height; row++) {
        int stars = height + 1 - row;

        for (int i = 0; i < stars; i++) {
            printf("*");
        }
        printf("\n");
    }
    return 0;
}
