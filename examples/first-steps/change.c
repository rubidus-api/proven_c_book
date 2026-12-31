#include <stdio.h>

int main(void)
{
    int change = 10000 - 3700;

    printf("5000: %d\n", change / 5000);
    change = change % 5000;
    printf("1000: %d\n", change / 1000);
    change = change % 1000;
    printf(" 500: %d\n", change / 500);
    change = change % 500;
    printf(" 100: %d\n", change / 100);
    return 0;
}
