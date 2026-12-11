/* Reference answer: load_be32 --- read 4 big-endian bytes from a buffer that may
   be misaligned. Reading byte by byte depends on neither alignment nor the
   machine's byte order. */
#include <stdint.h>
#include <stdio.h>

uint32_t load_be32(const unsigned char *p)
{
    return (uint32_t)p[0] << 24 |       /* widen *before* shifting */
           (uint32_t)p[1] << 16 |
           (uint32_t)p[2] << 8  |
           (uint32_t)p[3];
}

int main(void)
{
    const unsigned char buf[] = { 0x00, 0x00, 0x00, 0xDE, 0xAD, 0xBE, 0xEF };
    printf("0x%08X\n", (unsigned)load_be32(buf + 3));   /* an odd offset */
    return 0;
}
