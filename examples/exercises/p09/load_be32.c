/* 참고 답안: load_be32 --- 정렬이 맞지 않을 수 있는 버퍼에서 빅 엔디안
   4 바이트를 꺼낸다. 바이트 단위로 읽으므로 정렬과 기계의 바이트 순서에
   매이지 않는다. */
#include <stdint.h>
#include <stdio.h>

uint32_t load_be32(const unsigned char *p)
{
    return (uint32_t)p[0] << 24 |       /* 미는 *앞에* 넓힌다 */
           (uint32_t)p[1] << 16 |
           (uint32_t)p[2] << 8  |
           (uint32_t)p[3];
}

int main(void)
{
    const unsigned char buf[] = { 0x00, 0x00, 0x00, 0xDE, 0xAD, 0xBE, 0xEF };
    printf("0x%08X\n", (unsigned)load_be32(buf + 3));   /* 홀수 자리 */
    return 0;
}
