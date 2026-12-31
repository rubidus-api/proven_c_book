#include <stdio.h>

/* How many calls ways_recursive(n) makes: this one, and those it starts. */
int calls(int n)
{
    int before = 1;                       /* calls for 0 steps */
    int now = 1;                          /* calls for 1 step  */

    for (int i = 2; i <= n; i++) {
        int next = 1 + now + before;
        before = now;
        now = next;
    }
    return now;
}

int main(void)
{
    for (int n = 10; n <= 40; n += 10) {
        printf("%d steps: %d calls\n", n, calls(n));
    }
    return 0;
}
