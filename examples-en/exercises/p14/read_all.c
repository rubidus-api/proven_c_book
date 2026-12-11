/* Reference answer: read a stream to the end, with a ceiling. Do not ask for the
   size in advance; use only the byte count fread actually brought, and refuse
   rather than truncate beyond the ceiling. Tell end from error with ferror. */
#include <stdio.h>
#include <stdlib.h>

enum read_err { R_OK, R_TOO_BIG, R_IO, R_NOMEM };

[[nodiscard]]
static enum read_err read_all(FILE *in, size_t max, char **out, size_t *len)
{
    size_t cap = 0, n = 0;
    char *buf = nullptr;
    for (;;) {
        if (n == cap) {
            size_t ncap = cap ? cap * 2 : 64;
            if (ncap > max + 1) ncap = max + 1;            /* one byte past the ceiling reveals excess */
            if (ncap == cap) { free(buf); return R_TOO_BIG; }
            char *nb = realloc(buf, ncap);
            if (nb == nullptr) { free(buf); return R_NOMEM; }
            buf = nb;
            cap = ncap;
        }
        size_t got = fread(buf + n, 1, cap - n, in);       /* may bring less than asked */
        n += got;
        if (got == 0) break;
    }
    if (ferror(in)) { free(buf); return R_IO; }
    if (n > max) { free(buf); return R_TOO_BIG; }
    *out = buf;
    *len = n;
    return R_OK;
}

int main(void)
{
    static const char *const why[] = {
        "ok", "too big", "read error", "out of memory",
    };
    FILE *f = tmpfile();
    if (f == nullptr) return 1;
    for (int i = 0; i < 300; i++) fputc('a' + i % 26, f);
    for (size_t max = 299; max <= 301; max++) {
        rewind(f);
        char *data = nullptr;
        size_t len = 0;
        enum read_err e = read_all(f, max, &data, &len);
        printf("ceiling %zu: %s", max, why[e]);
        if (e == R_OK) printf(", %zu bytes", len);
        printf("\n");
        free(data);
    }
    fclose(f);
    return 0;
}
