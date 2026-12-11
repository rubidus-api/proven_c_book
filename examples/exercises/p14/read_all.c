/* 참고 답안: 스트림을 끝까지 읽되 상한을 둔다. 크기를 미리 묻지 않고, fread 가
   실제로 가져온 바이트 수만 쓰며, 상한을 넘으면 자르지 않고 거절한다. 끝과
   오류는 ferror 로 가른다. */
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
            if (ncap > max + 1) ncap = max + 1;            /* 상한보다 한 바이트 더 읽어 넘침을 안다 */
            if (ncap == cap) { free(buf); return R_TOO_BIG; }
            char *nb = realloc(buf, ncap);
            if (nb == nullptr) { free(buf); return R_NOMEM; }
            buf = nb;
            cap = ncap;
        }
        size_t got = fread(buf + n, 1, cap - n, in);       /* 요청한 만큼 오지 않을 수 있다 */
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
