/* 참고 답안: 포인터와 길이를 한 값으로 묶은 뷰와, 경계를 검사하는 자르기. off
   + len 을 셈하지 않고 len > size - off 로 견주어, 더하기가 넘칠 길을 없앤다. */
#include <stdint.h>
#include <stdio.h>

struct view { const unsigned char *ptr; size_t size; };

[[nodiscard]]
static bool slice_checked(struct view v, size_t off, size_t len, struct view *out)
{
    if (off > v.size || len > v.size - off)       /* off <= size 를 먼저 확인했으니 빼기는 안전 */
        return false;
    *out = (struct view){ v.ptr + off, len };
    return true;
}

int main(void)
{
    static const unsigned char packet[] = "HDR:payload-bytes";
    struct view all = { packet, sizeof packet - 1 };
    const size_t cases[][2] = {
        { 4, 7 }, { 4, 13 }, { 4, 14 }, { 17, 0 }, { 18, 0 }, { 4, SIZE_MAX },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        struct view s;
        if (slice_checked(all, cases[i][0], cases[i][1], &s))
            printf("off %zu len %zu: \"%.*s\"\n", cases[i][0], cases[i][1],
                   (int)s.size, (const char *)s.ptr);
        else
            printf("off %zu len %zu: refused\n", cases[i][0], cases[i][1]);
    }
    return 0;
}
