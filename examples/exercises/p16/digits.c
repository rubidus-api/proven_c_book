#include <stdio.h>

int main(void)
{
    int left = 4729;

    printf("%d\n", left / 1000);
    left = left % 1000;
    printf("%d\n", left / 100);
    left = left % 100;
    printf("%d\n", left / 10);
    left = left % 10;
    printf("%d\n", left);
    return 0;
}
