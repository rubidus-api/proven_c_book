/* 참고 답안: parse_int ---
   줄 전체가 int 하나일 때만 성공하고, 실패하면 *out 을 건드리지 않는다. */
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

    /* 숫자로 시작하지 않는다(빈 문자열 포함) */
    if (end == s)
        return false;
    if (*end != '\0')                       /* 뒤에 남은 글자가 있다: "12x" */
        return false;
    /* long 에도, int 에도 담겨야 한다 */
    if (errno == ERANGE || v < INT_MIN || v > INT_MAX)
        return false;
    *out = (int)v;                          /* 성공했을 때만 쓴다 */
    return true;
}

int main(void)
{
    const char *cases[] = {"42", "-2147483648", " 7", "", "12x", "x12",
                           "2147483648", "99999999999999999999"};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        int v = -1;                         /* 실패하면 -1 이 그대로 남아야 한다 */
        bool ok = parse_int(cases[i], &v);
        printf("%-24s -> %s, v = %d\n", cases[i], ok ? "ok" : "rejected", v);
    }
    return 0;
}
