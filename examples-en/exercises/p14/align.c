/* Reference answer: round up to a power-of-two boundary. First check that the
   boundary is a power of two, ask ckd_add whether x + (a - 1) overflows, then
   clear the low bits. */
#include <stdckdint.h>
#include <stdint.h>
#include <stdio.h>

[[nodiscard]] static bool align_up(size_t x, size_t a, size_t *out)
{
    if (a == 0 || (a & (a - 1)) != 0) return false;   /* powers of two only */
    size_t t;
    if (ckd_add(&t, x, a - 1)) return false;          /* no wrap near the top */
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
