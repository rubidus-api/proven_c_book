/* Reference answer: digit_sum ---
   the sum of the digits, negatives and INT_MIN included. */
#include <limits.h>
#include <stdio.h>

int digit_sum(int n)
{
    int sum = 0;
    while (n != 0) {
        /* for a negative n the remainder is negative: -123 % 10 == -3 */
        int d = n % 10;
        /* one digit is -9..9, so negating it cannot overflow */
        sum += d < 0 ? -d : d;
        /* truncation toward 0 brings negatives to 0 too */
        n /= 10;
    }
    return sum;
}

int main(void)
{
    int cases[] = {0, 7, 123, -123, INT_MAX, INT_MIN};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
        printf("%11d -> %d\n", cases[i], digit_sum(cases[i]));
    return 0;
}
