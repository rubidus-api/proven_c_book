/* 참고 답안: float_bits --- float 의 비트를 memcpy 로 uint32_t 에 옮긴다.
   포인터 캐스트와 달리 계약 안이고, 최적화하면 명령 하나로 접힌다. */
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
        /* 부호 1 비트, 지수 8 비트, 가수 23 비트(IEEE 754 binary32) */
        printf("%5.2f %08x sign %u exp %3u frac %06x\n", (double)xs[i],
               (unsigned)u, (unsigned)(u >> 31), (unsigned)(u >> 23 & 0xFF),
               (unsigned)(u & 0x7FFFFF));
    }
    return 0;
}
