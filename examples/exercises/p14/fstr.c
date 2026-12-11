/* 참고 답안: 용량이 정해진 문자열에 덧붙이기. 다 들어가지 않으면 한 바이트도
   쓰지 않고 거절한다 --- 원래 내용이 그대로 남는다. */
#include <stdio.h>
#include <string.h>

struct fstr { char *buf; size_t len, cap; };            /* cap 은 끝 문자 자리를 포함 */

[[nodiscard]] static bool fstr_append(struct fstr *s, const char *add, size_t n)
{
    if (n > s->cap - 1 - s->len) return false;           /* 넘치기 전에 견준다 */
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
