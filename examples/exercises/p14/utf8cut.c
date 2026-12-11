/* 참고 답안: n 바이트 안에서 글자 경계에 맞춰 자르기. 잘릴 자리가 이어
   바이트(10xxxxxx)이면 그 글자의 첫 바이트까지 물러선다. 입력이 올바른 UTF-8
   이라고 가정한다. */
#include <stdio.h>
#include <string.h>

static size_t utf8_cut(const char *s, size_t len, size_t n)
{
    if (len <= n) return len;
    size_t i = n;
    while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80)   /* s[i] 가 글자 중간이면 물러선다 */
        i--;
    return i;
}

int main(void)
{
    const char *title = "C 언어 입문";                     /* 「언」 · 「어」 · 「입」 · 「문」 은 3 바이트씩 */
    size_t len = strlen(title);
    for (size_t n = 2; n <= 7; n++) {
        size_t k = utf8_cut(title, len, n);
        bool split = ((unsigned char)title[n] & 0xC0) == 0x80;
        printf("limit %zu: plain cut %s, safe cut [%.*s] (%zu bytes)\n", n,
               split ? "splits a character" : "is on a boundary", (int)k, title, k);
    }
    return 0;
}
