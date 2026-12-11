/* 참고 답안: bits --- 1 인 비트 세기와 2의 거듭제곱 판정을 손으로 짜고,
   C23 <stdbit.h> 의 답과 모든 16비트 값에서 견준다. */
#include <stdbit.h>
#include <stdio.h>

unsigned count_ones(unsigned x)
{
    unsigned n = 0;
    while (x) {
        x &= x - 1;             /* 맨 아래의 1 을 하나 지운다 */
        n++;
    }
    return n;
}

bool is_pow2(unsigned x)
{
    return x != 0 && (x & (x - 1)) == 0;   /* 0 은 따로 막는다 */
}

int main(void)
{
    unsigned bad = 0;
    for (unsigned x = 0; x <= 0xFFFF; x++) {
        if (count_ones(x) != stdc_count_ones(x))
            bad++;
        if (is_pow2(x) != stdc_has_single_bit(x))
            bad++;
    }
    printf("mismatches: %u\n", bad);
    return 0;
}
