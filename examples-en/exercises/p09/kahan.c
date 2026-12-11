/* Reference answer: kahan --- add 0.1f ten thousand times, comparing the plain sum
   with Kahan summation, which collects the lost low-order part and feeds it
   back. */
#include <stdio.h>

float kahan_sum(const float *a, int n)
{
    float sum = 0.0f, c = 0.0f;     /* c: what was lost last time */
    for (int i = 0; i < n; i++) {
        float y = a[i] - c;
        float t = sum + y;
        c = (t - sum) - y;          /* the part that did not fit in t */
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
