/* 참고 답안: append --- 고정 버퍼에 문자열을 이어 붙인다. memccpy 가 널 문자에서
   멈춘 자리를 돌려주므로 끝을 다시 찾지 않는다. 자리가 모자라면 자른 뒤
   false 를 돌려준다. */
#include <stdio.h>
#include <string.h>

bool append(char *buf, size_t cap, size_t *len, const char *s)
{
    if (*len >= cap)
        return false;
    char *end = memccpy(buf + *len, s, '\0', cap - *len);
    if (!end) {                             /* 널 문자까지 들어가지 못했다 */
        buf[cap - 1] = '\0';
        *len = cap - 1;
        return false;
    }
    *len = (size_t)(end - buf) - 1;         /* end 는 널 문자 다음 자리 */
    return true;
}

int main(void)
{
    char buf[12] = "";
    size_t len = 0;
    bool a = append(buf, sizeof buf, &len, "abc");
    bool b = append(buf, sizeof buf, &len, "/def");
    bool c = append(buf, sizeof buf, &len, "/ghijk");
    printf("%d %d %d [%s] %zu\n", a, b, c, buf, len);
    return 0;
}
