/* 참고 답안: parse_long --- 문자열 전체가 long 하나일 때만 성공한다.
   숫자 없음 · 뒤에 남은 글자 · 범위 넘침을 모두 실패로 돌려준다. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

bool parse_long(const char *s, long *out)
{
    char *end;
    errno = 0;                              /* 직전에 0 으로 */
    long v = strtol(s, &end, 10);
    if (end == s)                           /* 숫자를 하나도 못 읽었다 */
        return false;
    if (errno == ERANGE)                    /* LONG_MAX/LONG_MIN 으로 잘렸다 */
        return false;
    if (*end != '\0')                       /* 뒤에 글자가 남았다 */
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
