/* Reference answer: parse_long --- succeed only when the whole string is one long.
   No digits, trailing characters and out-of-range all return failure. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

bool parse_long(const char *s, long *out)
{
    char *end;
    errno = 0;                              /* set to 0 just before */
    long v = strtol(s, &end, 10);
    if (end == s)                           /* no digits were read */
        return false;
    if (errno == ERANGE)                    /* clamped to LONG_MAX/LONG_MIN */
        return false;
    if (*end != '\0')                       /* characters left over */
        return false;
    *out = v;
    return true;
}

int main(void)
{
    const char *tests[] = { "42", "-17", "", "12abc", "99999999999999999999" };
    for (size_t i = 0; i < sizeof tests / sizeof tests[0]; i++) {
        long v = 0;
        if (parse_long(tests[i], &v))
            printf("\"%s\" -> %ld\n", tests[i], v);
        else
            printf("\"%s\" -> rejected\n", tests[i]);
    }
    return 0;
}
