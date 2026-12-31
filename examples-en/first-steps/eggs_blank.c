#include <stdio.h>

int main(void)
{
    int eggs = 50;

    printf("Boxes: %d\n", eggs / 12);
    printf("Left: %d\n", eggs);           /* here: the eggs left over */
    return 0;
}
