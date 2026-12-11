/* 참고 답안: kahan --- 0.1f 를 만 번 더할 때, 그냥 더한 합과
   잃은 아랫자리를 따로 모아 되돌리는 카한 합을 견준다. */
#include <stdio.h>

float kahan_sum(const float *a, int n)
{
    float sum = 0.0f, c = 0.0f;     /* c: 지난번에 잃은 몫 */
    for (int i = 0; i < n; i++) {
        float y = a[i] - c;
        float t = sum + y;
        c = (t - sum) - y;          /* t 에 담기지 못한 부분 */
        sum = t;
    }
    return sum;
}

int main(void)
{
    enum { N = 10000 };
    static float a[N];
    float plain = 0.0f;
    for (int i = 0; i < N; i++) {
        a[i] = 0.1f;
        plain += a[i];
    }
    printf("plain %.4f, kahan %.4f\n", plain, kahan_sum(a, N));
    return 0;
}
