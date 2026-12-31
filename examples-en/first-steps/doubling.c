#include <stdio.h>

int main(void)
{
    int won = 1;
    int day = 1;

    while (won < 1000) {
        won = won * 2;
        day++;
    }
    printf("Day %d: %d won\n", day, won);
    return 0;
}
