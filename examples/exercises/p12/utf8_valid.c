/* 참고 답안: utf8_valid ---
   바이트열이 올바른 UTF-8 인지 본다. 꼴만 맞는 것도 거절한다:
   지나치게 긴 인코딩, 서러게이트(U+D800–DFFF), U+10FFFF 너머. */
#include <stdio.h>
#include <string.h>

bool utf8_valid(const unsigned char *s, size_t n)
{
    size_t i = 0;
    while (i < n) {
        unsigned char b = s[i];
        size_t len;
        unsigned long cp, min;
        if (b < 0x80) { i++; continue; }                    /* ASCII */
        else if ((b & 0xE0) == 0xC0) { len = 2; cp = b & 0x1F; min = 0x80; }
        else if ((b & 0xF0) == 0xE0) { len = 3; cp = b & 0x0F; min = 0x800; }
        else if ((b & 0xF8) == 0xF0) { len = 4; cp = b & 0x07; min = 0x10000; }
        /* 이어짐 바이트로 시작 */
        else return false;
        if (n - i < len)
            return false;                                    /* 끝이 잘렸다 */
        for (size_t k = 1; k < len; k++) {
            if ((s[i + k] & 0xC0) != 0x80)
                /* 이어짐 바이트가 아니다 */
                return false;
            cp = (cp << 6) | (s[i + k] & 0x3F);
        }
        /* 지나치게 긴 인코딩 */
        if (cp < min)
            return false;
        if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        i += len;
    }
    return true;
}

int main(void)
{
    struct { const char *name; const char *bytes; } cases[] = {
        {"hangul", "\xED\x95\x9C"},          /* U+D55C '한' */
        {"overlong '/'", "\xC0\xAF"},        /* '/' 를 두 바이트로 --- 거절 */
        {"surrogate", "\xED\xA0\x80"},       /* U+D800 --- 거절 */
        {"truncated", "\xED\x95"},           /* 셋째 바이트가 없다 --- 거절 */
        {"emoji", "\xF0\x9F\x98\x80"},       /* U+1F600 */
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const unsigned char *b = (const unsigned char *)cases[i].bytes;
        printf("%-13s %s\n", cases[i].name,
               utf8_valid(b, strlen(cases[i].bytes)) ? "valid" : "rejected");
    }
    return 0;
}
