#include <stdio.h>

int main(void)
{
    int height = 4;

    for (int row = 1; row <= height; row++) {
        int stars = row;                  /* here: 4, 3, 2, 1 */

        for (int i = 0; i < stars; i++) {
            printf("*");
        }
        printf("\n");
    }
    return 0;
}
