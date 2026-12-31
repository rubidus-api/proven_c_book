#include <stdio.h>

struct stretch {
    int start;
    int length;
};

struct stretch longest_rise(const int temps[], int count)
{
    struct stretch best = { 0 };
    struct stretch now = { 0 };

    for (int i = 0; i < count; i++) {
        if (now.length > 0 && temps[i] > temps[i - 1]) {
            now.length++;
        } else {
            now = (struct stretch){ .start = i, .length = 1 };
        }
        if (now.length > best.length) {
            best = now;
        }
    }
    return best;
}

int main(void)
{
    int temps[8] = { 3, 5, 4, 6, 7, 9, 9, 10 };
    struct stretch a = longest_rise(temps, 8);
    struct stretch b = longest_rise(temps, 1);
    struct stretch c = longest_rise(temps, 0);

    printf("from day %d, %d days\n", a.start, a.length);
    printf("from day %d, %d days\n", b.start, b.length);
    printf("%d days\n", c.length);
    return 0;
}
