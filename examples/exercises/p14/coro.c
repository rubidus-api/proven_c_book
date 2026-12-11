/* 참고 답안: 스택 없는 코루틴. 상태 번호를 구조체에 두고 switch 로 이어서
   시작하므로, 지역 변수는 살아남지 않는다 --- 이어서 써야 할 값은 모두 구조체에
   둔다. 스스로 양보한 자리에서만 멈춘다. */
#include <stdio.h>

struct tok { int state; const char *p; const char *start; };   /* 양보를 넘어 살아야 할 것들 */

/* 다음 낱말을 돌려준다. 끝이면 0. 낱말은 start 와 길이로 */
static int next_word(struct tok *t)
{
    switch (t->state) {
    case 0:
        while (*t->p) {
            while (*t->p == ' ') t->p++;
            if (*t->p == '\0') break;
            t->start = t->p;
            while (*t->p && *t->p != ' ') t->p++;
            t->state = 1;
            return (int)(t->p - t->start);        /* 양보: 다음 호출은 case 1 에서 시작 */
    case 1:;
        }
        t->state = 2;
        [[fallthrough]];
    case 2:
        return 0;
    }
    return 0;
}

int main(void)
{
    struct tok a = { 0, "two coroutines take turns", nullptr };
    struct tok b = { 0, "without any thread", nullptr };
    int na, nb;
    do {                                            /* 둘이 번갈아 돈다 --- 같은 순간에 도는 일은 없다 */
        na = next_word(&a);
        if (na) printf("A: %.*s\n", na, a.start);
        nb = next_word(&b);
        if (nb) printf("  B: %.*s\n", nb, b.start);
    } while (na || nb);
    return 0;
}
