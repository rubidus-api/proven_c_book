/* <setjmp.h> — 저장한 자리로 되돌아가기. 흐름을 눈으로 따라간다. */
#include <setjmp.h>
#include <stdio.h>

static jmp_buf env;

static void deep(int level)
{
    printf("  going in to depth %d\n", level);
    if (level == 3) {
        puts("  trouble at depth 3 - longjmp(env, 42)");
        longjmp(env, 42);        /* 여기서 돌아가지 않는다 */
    }
    if (level < 5) deep(level + 1);   /* 조건을 두어야 컴파일러가 무한 재귀로 보지 않는다 */
    printf("  leaving depth %d normally\n", level);  /* 도달하지 않는다 */
}

int main(void)
{
    /* setjmp 는 *두 번* 값을 내놓는 것처럼 보인다:
       ① 직접 불렸을 때 0, ② longjmp 로 돌아왔을 때 그 val.
       값을 변수에 담는 것은 표준이 허락하지 않으므로 switch 의 제어식으로 쓴다. */
    switch (setjmp(env)) {
    case 0:
        puts("① setjmp returned 0 - meaning the place was saved");
        deep(1);
        puts("we never get here");
        break;
    case 42:
        puts("② setjmp returned 42 - so we came back through longjmp");
        puts("\ntrying longjmp(env, 0):");
        longjmp(env, 0);         /* 0 을 주어도 setjmp 는 1 을 돌려준다 */
    default:
        puts("② setjmp returned 1 - we gave 0 and got 1");
        break;
    }
    printf("\nsizeof(jmp_buf) = %zu bytes\n", sizeof(jmp_buf));
    return 0;
}
