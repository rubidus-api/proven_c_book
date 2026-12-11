/* 참고 답안: digit_sum --- 자리수의 합. 음수와 INT_MIN 까지. */
#include <limits.h>
#include <stdio.h>

int digit_sum(int n)
{
    int sum = 0;
    while (n != 0) {
        /* 음수면 나머지도 음수다: -123 % 10 == -3 */
        int d = n % 10;
        /* 자리 하나는 -9..9 라 부호를 바꿔도 넘치지 않는다 */
        sum += d < 0 ? -d : d;
        n /= 10;                        /* 0 을 향해 버리므로 음수도 0 에 닿는다 */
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
