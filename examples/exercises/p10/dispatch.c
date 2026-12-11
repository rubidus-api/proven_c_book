/* 참고 답안: dispatch --- 명령 이름과 처리 함수를 짝지은 표로 명령을
   나눈다. 명령을 더할 때 switch 를 고치지 않고 표에 한 줄을 더한다. */
#include <stdio.h>
#include <string.h>

typedef int handler(int arg);           /* 함수 타입에 이름을 준다 */

static int cmd_double(int x) { return 2 * x; }
static int cmd_negate(int x) { return -x; }
static int cmd_square(int x) { return x * x; }

static const struct {
    const char *name;
    handler *fn;
} commands[] = {
    { "double", cmd_double },
    { "negate", cmd_negate },
    { "square", cmd_square },
};

bool dispatch(const char *name, int arg, int *out)
{
    for (size_t i = 0; i < sizeof commands / sizeof commands[0]; i++)
        if (strcmp(commands[i].name, name) == 0) {
            *out = commands[i].fn(arg);   /* (*fn)(arg) 로 쓰지 않아도 된다 */
            return true;
        }
    return false;
}

int main(void)
{
    const char *tests[] = { "double", "square", "cube" };
    for (size_t i = 0; i < 3; i++) {
        int r;
        if (dispatch(tests[i], 7, &r))
            printf("%s 7 = %d\n", tests[i], r);
        else
            printf("%s: unknown command\n", tests[i]);
    }
    return 0;
}
