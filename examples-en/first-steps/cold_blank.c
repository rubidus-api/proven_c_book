#include <stdio.h>

int main(void)
{
    int temps[5] = {2, -8, 0, -5, 4};
    int cold = 0;

    for (int i = 0; i < 5; i++) {
        if (temps[i] != 0) {               /* here: only below zero */
            cold++;
        }
    }
    printf("Days below zero: %d\n", cold);
    return 0;
}
