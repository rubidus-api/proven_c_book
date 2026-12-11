/* Reference answer: utf8_valid ---
   check that a byte string is valid UTF-8. Reject what only looks right:
   overlong encodings, surrogates (U+D800–DFFF), beyond U+10FFFF. */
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
        /* starts with a continuation byte */
        else return false;
        if (n - i < len)
            /* cut off at the end */
            return false;
        for (size_t k = 1; k < len; k++) {
            if ((s[i + k] & 0xC0) != 0x80)
                /* not a continuation byte */
                return false;
            cp = (cp << 6) | (s[i + k] & 0x3F);
        }
        /* overlong encoding */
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
        {"hangul", "\xED\x95\x9C"},          /* U+D55C, Hangul 'han' */
        {"overlong '/'", "\xC0\xAF"},        /* '/' in two bytes --- rejected */
        {"surrogate", "\xED\xA0\x80"},       /* U+D800 --- rejected */
        {"truncated", "\xED\x95"},           /* third byte missing --- rejected */
        {"emoji", "\xF0\x9F\x98\x80"},       /* U+1F600 */
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const unsigned char *b = (const unsigned char *)cases[i].bytes;
        printf("%-13s %s\n", cases[i].name,
               utf8_valid(b, strlen(cases[i].bytes)) ? "valid" : "rejected");
    }
    return 0;
}
