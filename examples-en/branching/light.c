#include <stdio.h>

enum light { RED, GREEN, YELLOW };

const char *advice(enum light now)
{
    switch (now) {
    case RED:    return "stop";
    case GREEN:  return "go";
    case YELLOW: return "get ready to stop";
    }
    return "not a light";       /* a value outside the list ends up here */
}

int main(void)
{
    enum light now = GREEN;
    printf("now: %s\n", advice(now));

    for (int i = RED; i <= YELLOW + 1; i++) {
        printf("%d: %s\n", i, advice((enum light)i));
    }

    enum { BASE = 10, NEXT, LATER = 20 };
    printf("%d %d %d\n", BASE, NEXT, LATER);
    return 0;
}
