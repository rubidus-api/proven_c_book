/* 참고 답안: greeting --- 버퍼는 부르는 쪽이 주고, 잘렸는지는 반환값으로 알린다. */
#include <stdio.h>

int greeting(char *buf, size_t size, const char *name)
{
    /* 쓰려던 글자 수(끝 표시 제외) */
    return snprintf(buf, size, "hello, %s", name);
}

int main(void)
{
    char big[32];
    char small[8];

    int n = greeting(big, sizeof big, "Ada");
    printf("[%s] needed %d, %s\n", big, n,
           (size_t)n < sizeof big ? "fits" : "truncated");

    /* 8 칸에 "hello, Ada" 는 들어가지 않는다 */
    n = greeting(small, sizeof small, "Ada");
    printf("[%s] needed %d, %s\n", small, n,
           (size_t)n < sizeof small ? "fits" : "truncated");
    return 0;
}
