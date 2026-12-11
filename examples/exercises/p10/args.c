/* 참고 답안: args --- 인자가 없으면 쓰는 법을 표준 오류에 알리고
   EXIT_FAILURE 를, 있으면 하나씩 찍고 EXIT_SUCCESS 를 돌려준다.
   시험을 되풀이할 수 있게 일은 run 이 하고, main 은 두 경우를 돌려 본다. */
#include <stdio.h>
#include <stdlib.h>

int run(int argc, char *argv[])
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s FILE...\n", argv[0]);
        return EXIT_FAILURE;
    }
    for (char **p = argv + 1; *p; p++)  /* argv[argc] 는 널 포인터다 */
        printf("arg: %s\n", *p);
    return EXIT_SUCCESS;
}

int main(void)
{
    char *none[] = { "prog", nullptr };
    char *two[] = { "prog", "a b", "c", nullptr };
    int r1 = run(1, none);
    int r2 = run(3, two);
    printf("statuses: %d %d\n", r1, r2);
    return 0;
}
