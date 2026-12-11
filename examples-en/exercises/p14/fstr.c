/* Reference answer: append to a string of fixed capacity. If it does not all
   fit, refuse without writing a byte --- the original stays as it was. */
#include <stdio.h>
#include <string.h>

struct fstr { char *buf; size_t len, cap; };            /* cap includes the terminator */

[[nodiscard]] static bool fstr_append(struct fstr *s, const char *add, size_t n)
{
    if (n > s->cap - 1 - s->len) return false;           /* compare before writing */
    memcpy(s->buf + s->len, add, n);
    s->len += n;
    s->buf[s->len] = '\0';
    return true;
}

int main(void)
{
    char mem[12] = "";
    struct fstr s = { mem, 0, sizeof mem };
    const char *parts[] = { "user", "=", "kim", "-and-more" };
    for (int i = 0; i < 4; i++) {
        bool ok = fstr_append(&s, parts[i], strlen(parts[i]));
        printf("+ %-10s %-8s now \"%s\" (%zu/%zu)\n",
               parts[i], ok ? "ok" : "refused", s.buf, s.len, s.cap - 1);
    }
    return 0;
}
