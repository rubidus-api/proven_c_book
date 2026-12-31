#include <stdio.h>

/* known[n] is the answer for n steps, or 0 if it has not been worked out yet. */
int ways(int n, int known[])
{
    if (n <= 1) {
        return 1;
    }
    if (known[n] == 0) {
        known[n] = ways(n - 1, known) + ways(n - 2, known);
    }
    return known[n];
}

int main(void)
{
    int known[46] = { 0 };

    printf("%d\n", ways(10, known));
    printf("%d\n", ways(40, known));
    printf("%d\n", ways(45, known));
    return 0;
}
