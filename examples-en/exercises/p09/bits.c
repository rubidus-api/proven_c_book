/* Reference answer: bits --- hand-written bit counting and power-of-two test,
   checked against C23 <stdbit.h> for every 16-bit value. */
#include <stdbit.h>
#include <stdio.h>

unsigned count_ones(unsigned x)
{
    unsigned n = 0;
    while (x) {
        x &= x - 1;             /* clear the lowest 1 */
        n++;
    }
    return n;
}

bool is_pow2(unsigned x)
{
    return x != 0 && (x & (x - 1)) == 0;   /* 0 is excluded explicitly */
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
