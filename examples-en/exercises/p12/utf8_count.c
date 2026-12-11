/* Reference answer: utf8_count ---
   count the code points of a string already checked to be valid UTF-8.
   Every byte that is not a continuation byte (10xxxxxx) starts a character. */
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
