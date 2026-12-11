/* Reference answer: parse_int ---
   succeeds only if the whole string is one int, and leaves *out alone on failure. */
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

[[nodiscard]]
bool parse_int(const char *s, int *out)
{
    char *end = nullptr;
    errno = 0;
    long v = strtol(s, &end, 10);

    /* does not start with a number (empty string included) */
    if (end == s)
        return false;
    if (*end != '\0')                       /* characters are left over: "12x" */
        return false;
    /* must fit in long, and in int */
    if (errno == ERANGE || v < INT_MIN || v > INT_MAX)
        return false;
    *out = (int)v;                          /* write only on success */
    return true;
}

int main(void)
{
    const char *cases[] = {"42", "-2147483648", " 7", "", "12x", "x12",
                           "2147483648", "99999999999999999999"};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        int v = -1;                         /* on failure -1 must stay as it is */
        bool ok = parse_int(cases[i], &v);
        printf("%-24s -> %s, v = %d\n", cases[i], ok ? "ok" : "rejected", v);
    }
    return 0;
}
