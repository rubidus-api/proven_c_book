/* 참고 답안: 필드별 직렬화 --- 바이트 순서를 내가 정하고(빅 엔디안),
   고정 폭 필드를 하나씩 적는다. 구조체는 8 바이트여도 형식은 7 바이트다. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

struct rec {
    uint16_t id;
    uint32_t value;
    char     tag;
};

enum { REC_SIZE = 7 };                  /* 형식이 정한 크기 */

static void encode(const struct rec *r, unsigned char out[REC_SIZE])
{
    out[0] = (unsigned char)(r->id >> 8);
    out[1] = (unsigned char)r->id;
    out[2] = (unsigned char)(r->value >> 24);
    out[3] = (unsigned char)(r->value >> 16);
    out[4] = (unsigned char)(r->value >> 8);
    out[5] = (unsigned char)r->value;
    out[6] = (unsigned char)r->tag;
}

static bool decode(const unsigned char *in, size_t n, struct rec *r)
{
    if (n < REC_SIZE)                   /* 모자란 입력에는 손대지 않는다 */
        return false;
    r->id = (uint16_t)((uint16_t)in[0] << 8 | in[1]);
    r->value = (uint32_t)in[2] << 24 | (uint32_t)in[3] << 16
             | (uint32_t)in[4] << 8 | in[5];
    r->tag = (char)in[6];
    return true;
}

int main(void)
{
    struct rec r = { .id = 7, .value = 123456, .tag = 'A' }, back;
    unsigned char buf[REC_SIZE];
    encode(&r, buf);
    printf("sizeof %zu, wire %d:", sizeof r, REC_SIZE);
    for (int i = 0; i < REC_SIZE; i++)
        printf(" %02x", buf[i]);
    putchar('\n');
    if (decode(buf, sizeof buf, &back))
        printf("%u %u %c\n", (unsigned)back.id, (unsigned)back.value, back.tag);
    printf("short input: %s\n", decode(buf, 5, &back) ? "accepted" : "rejected");
    return 0;
}
