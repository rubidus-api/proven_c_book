/* Reference answer: a function that reads one field. It skips only horizontal
   space, requires a digit after any sign, and rejects values out of range. On
   failure *out is untouched and *rest points where it stopped. */
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

enum field_err { F_OK, F_EMPTY, F_BAD, F_RANGE };

static enum field_err parse_field(const char *p, const char **rest, int64_t *out)
{
    while (*p == ' ' || *p == '\t') p++;                  /* not isspace */
    *rest = p;
    if (*p == '\0' || *p == ',' || *p == '\n' || (*p == '\r' && p[1] == '\n'))
        return F_EMPTY;
    const char *d = p;
    if (*d == '+' || *d == '-') d++;
    /* stop before strtoll skips space */
    if (!isdigit((unsigned char)*d))
        return F_BAD;
    errno = 0;
    char *end;
    long long v = strtoll(p, &end, 10);
    if (errno == ERANGE) return F_RANGE;
#if LLONG_MIN < INT64_MIN || LLONG_MAX > INT64_MAX
    if (v < INT64_MIN || v > INT64_MAX) return F_RANGE;
#endif
    /* written only on success */
    *out = (int64_t)v;
    *rest = end;
    return F_OK;
}

int main(void)
{
    static const char *const name[] = {
        "ok", "empty field", "bad integer", "out of range",
    };
    static const struct { const char *show, *in; } t[] = {
        { "\" 42,\"", " 42," },     { "\"-7\\r\\n\"", "-7\r\n" },
        { "\"+ 5\"", "+ 5" },       { "\"\\n5\"", "\n5" },
        { "\",\"", "," },           { "\"- 3\"", "- 3" },
        { "\"9999...9\" (20)", "99999999999999999999" },
        { "\" \\t INT64_MIN\"", " \t-9223372036854775808" },
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) {
        int64_t v = -999;
        const char *rest;
        enum field_err e = parse_field(t[i].in, &rest, &v);
        printf("%-18s %-12s value %lld, rest at %td\n",
               t[i].show, name[e], (long long)v, rest - t[i].in);
    }
    return 0;
}
