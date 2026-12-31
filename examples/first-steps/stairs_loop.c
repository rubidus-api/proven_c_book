#include <stdio.h>

int ways_loop(int steps)
{
    int before = 1;                       /* ways for 0 steps */
    int now = 1;                          /* ways for 1 step  */

    for (int n = 2; n <= steps; n++) {
        int next = now + before;
        before = now;
        now = next;
    }
    return now;
}

int main(void)
{
    for (int n = 1; n <= 6; n++) {
        printf("%d steps: %d\n", n, ways_loop(n));
    }
    return 0;
}
