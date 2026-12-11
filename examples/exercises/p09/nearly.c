/* 참고 답안: nearly_equal --- 0 근처에서는 절대 오차로, 그 밖에서는
   상대 오차로 견준다. 허용 오차는 호출자가 그 계산에 맞게 준다. */
#include <math.h>
#include <stdio.h>

bool nearly_equal(double a, double b, double rel, double abs_tol)
{
    if (isnan(a) || isnan(b))
        return false;
    if (a == b)                             /* 같은 무한대도 여기서 */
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
