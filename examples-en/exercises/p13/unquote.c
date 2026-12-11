/* Reference answer: read one cell that starts with a quote. Commas inside are
   plain bytes and "" is one ". A line ending before the closing quote is an
   unclosed quote; anything but a comma or line end after it is a stray quote. */
#include <stdio.h>

static const char *unquote(const char *p, char *out, size_t cap, const char **rest)
{
    size_t n = 0;
    p++;                                                   /* opening quote */
    for (;;) {
        if (*p == '\0' || *p == '\n' || (*p == '\r' && p[1] == '\n'))
            return "unclosed quote";
        if (*p == '"') {
            if (p[1] != '"') { p++; break; }               /* closing quote */
            p++;                                           /* "" is one " byte */
        }
        if (n + 1 >= cap) return "cell too long";
        out[n++] = *p++;
    }
    out[n] = '\0';
    while (*p == ' ' || *p == '\t') p++;
    if (*p != ',' && *p != '\0' && *p != '\n' && !(*p == '\r' && p[1] == '\n'))
        return "stray quote";
    *rest = p;
    return nullptr;
}

int main(void)
{
    const char *in[] = {
        "\"12\",3", "\"1,5\"", "\"say \"\"hi\"\"\" ,", "\"open", "\"a\"b,", "\"\"",
    };
    for (size_t i = 0; i < sizeof in / sizeof in[0]; i++) {
        char cell[32];
        const char *rest = nullptr;
        const char *err = unquote(in[i], cell, sizeof cell, &rest);
        if (err)
            printf("%-18s error: %s\n", in[i], err);
        else
            printf("%-18s cell [%s], next '%c'\n", in[i], cell,
                   *rest ? *rest : '$');
    }
    return 0;
}
