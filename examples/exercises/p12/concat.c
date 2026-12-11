/* 참고 답안: concat --- 두 문자열을 이은 새 문자열을 할당해 돌려준다.
   길이의 합과 널 문자 자리를 ckd_add 로 더해 감기는 일을 막는다. */
#include <stdckdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *concat(const char *a, const char *b)
{
    size_t la = strlen(a), lb = strlen(b), size;
    if (ckd_add(&size, la, lb) || ckd_add(&size, size, 1))
        return nullptr;
    char *r = malloc(size);
    if (!r)
        return nullptr;
    memcpy(r, a, la);
    memcpy(r + la, b, lb + 1);              /* b 의 널 문자까지 */
    return r;
}

int main(void)
{
    char *s = concat("hello, ", "world");
    if (!s)
        return 1;
    printf("%s (%zu)\n", s, strlen(s));
    free(s);
    return 0;
}
