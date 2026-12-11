/* Reference answer: double_to_int ---
   ask whether it fits first, and convert only if it does. */
#include <limits.h>
#include <math.h>
#include <stdio.h>

[[nodiscard]]
bool double_to_int(double d, int *out)
{
    /* every comparison with NaN is false, so NaN fails the range check below */
    /* INT_MIN - 1 and INT_MAX + 1 are exact in double (integers within 53 bits) */
    if (!(d > (double)INT_MIN - 1.0 && d < (double)INT_MAX + 1.0))
        return false;
    *out = (int)d;                      /* here the truncated value fits in int */
    return true;
}

int main(void)
{
    double cases[] = {3.9, -3.9, 2147483647.5, 2147483648.0,
                      -2147483648.9, -2147483649.0, 1e10, NAN};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        int v = 0;
        if (double_to_int(cases[i], &v))
            printf("%-16.1f -> %d\n", cases[i], v);
        else
            printf("%-16.1f -> rejected\n", cases[i]);
    }
    return 0;
}
