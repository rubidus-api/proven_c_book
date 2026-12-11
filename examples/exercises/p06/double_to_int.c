/* 참고 답안: double_to_int --- 담기는지 먼저 묻고, 담길 때만 바꾼다. */
#include <limits.h>
#include <math.h>
#include <stdio.h>

[[nodiscard]]
bool double_to_int(double d, int *out)
{
    /* NaN 은 어떤 비교도 거짓이라 아래 범위 검사를 통과하지 못한다 */
    /* INT_MIN - 1 과 INT_MAX + 1 은 double 로 정확히 적힌다(53 비트 안의 정수) */
    if (!(d > (double)INT_MIN - 1.0 && d < (double)INT_MAX + 1.0))
        return false;
    *out = (int)d;                      /* 여기서는 버린 값이 int 에 담긴다 */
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
