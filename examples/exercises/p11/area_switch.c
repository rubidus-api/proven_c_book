/* 참고 답안: 종류가 닫혀 있으면 열거형과 switch 하나. default 를 두지 않으면,
   종류를 더하고 갈래를 잊었을 때 -Wall 의 -Wswitch 가 그 자리를 알려 준다. */
#include <stdio.h>

enum kind { CIRCLE, RECT, TRIANGLE };
struct shape { enum kind kind; double a, b; };

static double area(const struct shape *s)
{
    switch (s->kind) {                 /* default 없음 --- 일부러 */
    case CIRCLE:   return 3.14159 * s->a * s->a;
    case RECT:     return s->a * s->b;
    case TRIANGLE: return s->a * s->b / 2;
    }
    return 0;                          /* 잘못된 값이 들어왔을 때만 */
}

/* 새 연산은 함수 하나를 더하면 된다 */
static void draw(const struct shape *s)
{
    static const char *const names[] = { "circle", "rect", "triangle" };
    printf("%-8s %.2f\n", names[s->kind], area(s));
}

int main(void)
{
    const struct shape v[] = {
        { CIRCLE, 1, 0 }, { RECT, 2, 3 }, { TRIANGLE, 4, 5 },
    };
    for (size_t i = 0; i < sizeof v / sizeof v[0]; i++)
        draw(&v[i]);
    return 0;
}
