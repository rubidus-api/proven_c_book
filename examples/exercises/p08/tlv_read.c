/* 참고 답안: 태그 · 길이 · 값 읽기 --- 아는 태그는 읽고
   모르는 태그는 길이만큼 건너뛴다.
   길이는 두 번 확인한다: 형식의 상한, 그리고 남은 바이트. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

enum { TAG_NAME = 1, TAG_SCORE = 2, MAX_FIELD = 64 };

struct rec { char name[MAX_FIELD + 1]; unsigned score; };

static bool read_tlv(const unsigned char *p, size_t n, struct rec *r)
{
    size_t pos = 0;
    *r = (struct rec){ };
    while (pos < n) {
        if (n - pos < 2)                /* 태그와 길이가 들어갈 자리 */
            return false;
        unsigned tag = p[pos], len = p[pos + 1];
        pos += 2;
        if (len > MAX_FIELD || len > n - pos)   /* 상한, 그리고 남은 바이트 */
            return false;
        if (tag == TAG_NAME) {
            memcpy(r->name, p + pos, len);
            r->name[len] = '\0';
        } else if (tag == TAG_SCORE && len == 1) {
            r->score = p[pos];
        }                               /* 모르는 태그는 건너뛴다 */
        pos += len;
    }
    return true;
}

int main(void)
{
    const unsigned char v2[] = { 1, 3, 'A', 'd', 'a', 9, 2, 'r', 'd', 2, 1, 88 };
    const unsigned char liar[] = { 1, 200, 'A' };
    struct rec r;
    if (read_tlv(v2, sizeof v2, &r))
        printf("%s %u\n", r.name, r.score);
    printf("liar: %s\n", read_tlv(liar, sizeof liar, &r) ? "accepted" : "rejected");
    return 0;
}
