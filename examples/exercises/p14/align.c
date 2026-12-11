/* 참고 답안: 2 의 거듭제곱 경계로 올리기. 경계가 2 의 거듭제곱인지 먼저 보고,
   x + (a - 1) 이 넘치지 않는지 ckd_add 로 묻은 뒤 아래 비트를 지운다. */
#include <stdckdint.h>
#include <stdint.h>
#include <stdio.h>

[[nodiscard]] static bool align_up(size_t x, size_t a, size_t *out)
{
    if (a == 0 || (a & (a - 1)) != 0) return false;   /* 2 의 거듭제곱만 */
    size_t t;
    if (ckd_add(&t, x, a - 1)) return false;          /* 끝 가까이에서 감기지 않게 */
    *out = t & ~(a - 1);
    return true;
}

int main(void)
{
    const size_t cases[][2] = { { 13, 8 }, { 16, 8 }, { 0, 16 }, { 13, 12 },
                                { SIZE_MAX - 3, 8 } };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        size_t r;
        if (align_up(cases[i][0], cases[i][1], &r))
            printf("align_up(%zu, %zu) = %zu\n", cases[i][0], cases[i][1], r);
        else
            printf("align_up(%zu, %zu): refused\n", cases[i][0], cases[i][1]);
    }
    return 0;
}
