/* Reference answer: nearly_equal --- compare with an absolute tolerance near 0
   and a relative one elsewhere. The caller supplies tolerances that fit the
   calculation. */
#include <math.h>
#include <stdio.h>

bool nearly_equal(double a, double b, double rel, double abs_tol)
{
    if (isnan(a) || isnan(b))
        return false;
    if (a == b)                             /* equal infinities too */
        return true;
    double diff = fabs(a - b);
    if (diff <= abs_tol)
        return true;
    return diff <= rel * fmax(fabs(a), fabs(b));
}

int main(void)
{
    printf("%d %d %d %d\n",
           nearly_equal(0.1 + 0.2, 0.3, 1e-12, 1e-15),
           nearly_equal(1e9, 1e9 + 1e-3, 1e-12, 1e-15),
           nearly_equal(1e-12, 2e-12, 1e-9, 1e-15),
           nearly_equal(NAN, NAN, 1e-9, 1e-15));
    return 0;
}
