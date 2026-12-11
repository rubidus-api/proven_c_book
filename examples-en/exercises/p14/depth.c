/* Reference answer: a bracket checker without recursion. The explicit stack's
   depth is capped by max_depth, chosen by the caller, so even a depth bomb is
   refused within fixed memory. */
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
            if (top == max_depth) return D_TOO_DEEP;      /* hold the resource and count it */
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
    size_t n = 100000;                                    /* a hundred thousand brackets */
    char *bomb = malloc(n + 1);
    if (bomb == nullptr) return 1;
    memset(bomb, '[', n);
    bomb[n] = '\0';
    printf("%-22s %s\n", "100000 x '['", why[check(bomb, MAX, stack)]);
    free(bomb);
    return 0;
}
