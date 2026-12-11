/* Reference answer: a view binding pointer and length into one value, and a
   slice that checks its bounds. Instead of computing off + len, compare len >
   size - off, so no addition can overflow. */
#include <stdint.h>
#include <stdio.h>

struct view { const unsigned char *ptr; size_t size; };

[[nodiscard]]
static bool slice_checked(struct view v, size_t off, size_t len, struct view *out)
{
    if (off > v.size || len > v.size - off)       /* off <= size checked first, so the subtraction is safe */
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
