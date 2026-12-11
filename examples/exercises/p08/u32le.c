/* 참고 답안: put_u32le · get_u32le --- 시프트로 적으면 기계의 엔디안과 상관없이
   같은 바이트가 나온다. 읽을 때는 바이트를 먼저 uint32_t 로 넓힌 뒤에 민다. */
#include <stdint.h>
#include <stdio.h>

static void put_u32le(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

static uint32_t get_u32le(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8
         | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int main(void)
{
    unsigned char b[4];
    put_u32le(b, 0x80030201);
    printf("%02x %02x %02x %02x -> %#x\n", b[0], b[1], b[2], b[3],
           (unsigned)get_u32le(b));
    return 0;
}
