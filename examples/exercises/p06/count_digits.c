#include <stdio.h>

int count_digits(unsigned n)
{
    int digits = 0;

    do {
        digits++;
        n /= 10;
    } while (n > 0);
    return digits;
}

int main(void)
{
    unsigned tries[] = {0, 7, 10, 999, 1000, 4294967295u};

    for (size_t i = 0; i < sizeof tries / sizeof tries[0]; i++) {
        printf("%u -> %d\n", tries[i], count_digits(tries[i]));
    }
    return 0;
}
