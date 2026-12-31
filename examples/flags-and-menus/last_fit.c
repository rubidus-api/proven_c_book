#include <limits.h>
#include <stdio.h>

int main(void)
{
    int before = 1;
    int now = 1;
    int steps = 1;

    while (now <= INT_MAX - before) {     /* ask before adding */
        int next = now + before;
        before = now;
        now = next;
        steps++;
    }
    printf("%d steps: %d ways. One more does not fit.\n", steps, now);
    return 0;
}
