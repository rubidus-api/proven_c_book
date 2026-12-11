/* Reference answer: reverse --- reverse an array in place. */
#include <stdio.h>
#include <stddef.h>

void reverse(int *a, size_t n)
{
    for (size_t i = 0; i < n / 2; i++) {   /* runs not even once when n is 0 or 1 */
        int t = a[i];
        a[i] = a[n - 1 - i];                /* n - 1 is computed only when n > 0 */
        a[n - 1 - i] = t;
    }
}

static void show(const char *label, const int *a, size_t n)
{
    printf("%s:", label);
    for (size_t i = 0; i < n; i++)
        printf(" %d", a[i]);
    printf("\n");
}

int main(void)
{
    int one[1] = {7};
    int four[4] = {1, 2, 3, 4};
    int five[5] = {1, 2, 3, 4, 5};

    reverse(nullptr, 0);                    /* 0 elements: must touch nothing */
    reverse(one, 1);
    reverse(four, 4);
    reverse(five, 5);                       /* odd count: the middle stays put */
    show("empty", nullptr, 0);
    show("one", one, 1);
    show("four", four, 4);
    show("five", five, 5);
    return 0;
}
