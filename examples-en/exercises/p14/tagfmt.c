/* Reference answer: tagged arguments and a {} placeholder. Each argument carries
   its type in its tag, so format and argument types cannot disagree; a count
   mismatch between placeholders and arguments is an error, and a short buffer is
   refused. */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

enum tag { T_INT, T_STR, T_DBL };
struct arg { enum tag tag; union { int64_t i; const char *s; double d; }; };
#define ARG_I(x) ((struct arg){ .tag = T_INT, .i = (x) })
#define ARG_S(x) ((struct arg){ .tag = T_STR, .s = (x) })
#define ARG_D(x) ((struct arg){ .tag = T_DBL, .d = (x) })

enum fmt_err { F_OK, F_COUNT, F_SPACE };

[[nodiscard]] static enum fmt_err fmt(char *out, size_t cap, const char *f,
                                      const struct arg *a, size_t n)
{
    size_t len = 0, used = 0;
    char piece[32];
    for (; *f; f++) {
        const char *src = f;
        size_t k = 1;
        if (f[0] == '{' && f[1] == '}') {
            if (used == n) return F_COUNT;                /* more placeholders than arguments */
            const struct arg *x = &a[used++];
            int w = 0;
            if (x->tag == T_INT)
                w = snprintf(piece, sizeof piece, "%" PRId64, x->i);
            if (x->tag == T_DBL)
                w = snprintf(piece, sizeof piece, "%g", x->d);
            src = x->tag == T_STR ? x->s : piece;
            k = x->tag == T_STR ? strlen(x->s) : (size_t)w;
            f++;
        }
        if (k > cap - 1 - len) return F_SPACE;            /* never truncate */
        memcpy(out + len, src, k);
        len += k;
    }
    if (used != n) return F_COUNT;                        /* arguments left over */
    out[len] = '\0';
    return F_OK;
}

int main(void)
{
    static const char *const why[] = { "ok", "count mismatch", "no space" };
    char buf[32];
    struct arg a[] = { ARG_S("kim"), ARG_I(42), ARG_D(0.5) };
    const char *forms[] = {
        "{} has {} points ({})", "{} has {} points", "{}: {} {} {}",
        "player {} scored {} points with ratio {}",
    };
    for (int i = 0; i < 4; i++) {
        enum fmt_err e = fmt(buf, sizeof buf, forms[i], a, 3);
        printf("%-42s %s%s%s\n", forms[i], e == F_OK ? "-> \"" : why[e],
               e == F_OK ? buf : "", e == F_OK ? "\"" : "");
    }
    return 0;
}
