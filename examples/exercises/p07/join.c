/* 참고 답안: join ---
   두 문자열을 이어 새로 빌린 기억에 담는다. 크기 셈부터 넘침 검사. */
#include <stdckdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

[[nodiscard]]
char *join(const char *a, const char *b)
{
    size_t la = strlen(a);
    size_t lb = strlen(b);
    size_t size;
    /* + 1 은 끝 표시의 자리 */
    if (ckd_add(&size, la, lb) || ckd_add(&size, size, 1))
        return nullptr;
    char *s = malloc(size);
    if (s == nullptr)
        return nullptr;
    memcpy(s, a, la);
    memcpy(s + la, b, lb + 1);              /* b 의 끝 표시까지 함께 옮긴다 */
    return s;
}

int main(void)
{
    char *s = join("proven", "_c");
    char *t = join("", "");
    if (s == nullptr || t == nullptr) {
        free(s);
        free(t);
        return 1;
    }
    printf("[%s] (%zu) [%s] (%zu)\n", s, strlen(s), t, strlen(t));
    /* 빌린 쪽이 아니라 받은 쪽이 돌려준다 */
    free(s);
    free(t);
    return 0;
}
