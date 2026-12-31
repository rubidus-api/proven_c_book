#include <stdio.h>

int ways(int steps)
{
    if (steps < 0) {
        return 0;
    }
    if (steps == 0) {
        return 1;
    }
    return ways(steps - 1) + ways(steps - 2) + ways(steps - 3);
}

int main(void)
{
    for (int n = 1; n <= 6; n++) {
        printf("%d steps: %d\n", n, ways(n));
    }
    return 0;
}
