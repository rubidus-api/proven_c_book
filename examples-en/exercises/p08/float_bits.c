/* Reference answer: float_bits --- move a float's bits into a uint32_t with
   memcpy. Unlike a pointer cast it is within the contract, and optimisation
   folds it into one instruction. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t float_bits(float f)
{
    static_assert(sizeof(uint32_t) == sizeof(float));
    uint32_t u;
    memcpy(&u, &f, sizeof u);
    return u;
}

int main(void)
{
    const float xs[] = { 1.0f, -2.5f, 0.1f };
    for (size_t i = 0; i < sizeof xs / sizeof xs[0]; i++) {
        uint32_t u = float_bits(xs[i]);
        /* sign 1 bit, exponent 8 bits, fraction 23 bits (IEEE 754 binary32) */
        printf("%5.2f %08x sign %u exp %3u frac %06x\n", (double)xs[i],
               (unsigned)u, (unsigned)(u >> 31), (unsigned)(u >> 23 & 0xFF),
               (unsigned)(u & 0x7FFFFF));
    }
    return 0;
}
