/* 참고 답안: 재귀 없이 괄호의 짝을 보는 검사기. 명시적 스택의 깊이를 부르는
   쪽이 정한 max_depth 로 막아, 깊이 폭탄도 정해진 기억 안에서 거절한다. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum depth_err { D_OK, D_MISMATCH, D_TOO_DEEP, D_UNCLOSED };

[[nodiscard]]
static enum depth_err check(const char *s, size_t max_depth, char *stack)
{
    size_t top = 0;
    for (; *s; s++) {
        if (*s == '[' || *s == '{') {
            if (top == max_depth) return D_TOO_DEEP;      /* 자원을 손에 쥐고 센다 */
            stack[top++] = *s == '[' ? ']' : '}';
        } else if (*s == ']' || *s == '}') {
            if (top == 0 || stack[--top] != *s) return D_MISMATCH;
        }
    }
    return top == 0 ? D_OK : D_UNCLOSED;
}

int main(void)
{
    static const char *const why[] = { "ok", "mismatch", "too deep", "unclosed" };
    enum { MAX = 32 };
    char stack[MAX];
    const char *in[] = { "{\"a\":[1,{\"b\":[]}]}", "[1,2}", "[[[", "[]]" };
    for (int i = 0; i < 4; i++)
        printf("%-22s %s\n", in[i], why[check(in[i], MAX, stack)]);
    size_t n = 100000;                                    /* 십만 겹의 괄호 */
    char *bomb = malloc(n + 1);
    if (bomb == nullptr) return 1;
    memset(bomb, '[', n);
    bomb[n] = '\0';
    printf("%-22s %s\n", "100000 x '['", why[check(bomb, MAX, stack)]);
    free(bomb);
    return 0;
}
