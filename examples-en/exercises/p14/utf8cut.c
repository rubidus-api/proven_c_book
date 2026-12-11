/* Reference answer: cut within n bytes on a character boundary. If the cut falls
   on a continuation byte (10xxxxxx), step back to the first byte of that
   character. The input is assumed to be valid UTF-8. */
#include <stdio.h>
#include <string.h>

static size_t utf8_cut(const char *s, size_t len, size_t n)
{
    if (len <= n) return len;
    size_t i = n;
    while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80)   /* back off while s[i] is mid-character */
        i--;
    return i;
}

int main(void)
{
    const char *title = "C 언어 입문";                     /* each Hangul syllable is 3 bytes */
    size_t len = strlen(title);
    for (size_t n = 2; n <= 7; n++) {
        size_t k = utf8_cut(title, len, n);
        bool split = ((unsigned char)title[n] & 0xC0) == 0x80;
        printf("limit %zu: plain cut %s, safe cut [%.*s] (%zu bytes)\n", n,
               split ? "splits a character" : "is on a boundary", (int)k, title, k);
    }
    return 0;
}
