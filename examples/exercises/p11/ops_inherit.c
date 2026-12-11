/* 참고 답안: 파생 표가 기반 표를 첫 멤버로 품는다. 덮어쓰지 않은 칸에는 기반
   함수를 적고, 원의 describe 는 기반 함수를 이름으로 불러(상위 호출) 제 몫을
   덧붙인다. */
#include <stdio.h>

struct shape;
struct shape_ops {
    double (*area)(const struct shape *);
    void   (*describe)(const struct shape *);
};
struct shape {
    const struct shape_ops *ops;
    const char             *name;
    double                  a;           /* 원은 반지름, 정사각형은 한 변 */
};

struct circle_ops {
    struct shape_ops base;               /* 첫 멤버: 기반 표 */
    double (*diameter)(const struct shape *);
};

static void shape_describe(const struct shape *s)
{
    printf("%s: area %.2f", s->name, s->ops->area(s));
}

static double circle_area(const struct shape *s) { return 3.14159 * s->a * s->a; }
static double circle_diameter(const struct shape *s) { return 2 * s->a; }
static void circle_describe(const struct shape *s)
{
    shape_describe(s);                   /* 상위 호출 --- 직접 호출이다 */
    const struct circle_ops *co = (const struct circle_ops *)s->ops;
    printf(", diameter %.2f", co->diameter(s));
}
static double square_area(const struct shape *s) { return s->a * s->a; }

static const struct circle_ops circle_ops = {
    .base     = { .area = circle_area, .describe = circle_describe },
    .diameter = circle_diameter,
};
static const struct shape_ops square_ops = {
    .area = square_area, .describe = shape_describe,   /* 물려받기 */
};

int main(void)
{
    struct shape shapes[] = {
        { .ops = &circle_ops.base, .name = "circle", .a = 1.0 },
        { .ops = &square_ops,      .name = "square", .a = 2.0 },
    };
    for (size_t i = 0; i < 2; i++) {
        shapes[i].ops->describe(&shapes[i]);
        putchar('\n');
    }
    printf("same address: %d\n",
           (const void *)&circle_ops == (const void *)&circle_ops.base);
    return 0;
}
