#include <stdio.h>

int sum_loop(int n)
{
    int sum = 0;

    for (int i = 1; i <= n; i++) {
        sum += i;
    }
    return sum;
}

int sum_to(int n)
{
    if (n <= 0) {
        return 0;
    }
    return sum_to(n - 1) + n;
}

int main(void)
{
    for (int n = 1; n <= 10; n++) {
        printf("%d: %d %d\n", n, sum_loop(n), sum_to(n));
    }
    return 0;
}
