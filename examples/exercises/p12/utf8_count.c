/* 참고 답안: utf8_count ---
   올바른 UTF-8 이라고 확인된 문자열의 코드 포인트 수를 센다.
   이어짐 바이트(10xxxxxx)가 아닌 바이트마다 글자 하나가 시작된다. */
#include <stdio.h>
#include <string.h>

size_t utf8_count(const char *s)
{
    size_t n = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++)
        if ((*p & 0xC0) != 0x80)
            n++;
    return n;
}

int main(void)
{
    const char *words[] = {"cafe", "café", "한글\U0001F600", "e\xCC\x81"};
    for (int i = 0; i < 4; i++)
        printf("bytes %2zu  code points %zu\n",
               strlen(words[i]), utf8_count(words[i]));
    return 0;
}
