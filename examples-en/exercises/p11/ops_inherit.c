/* Reference answer: the derived table embeds the base table as its first member.
   Slots not overridden hold the base function, and the circle's describe calls
   the base by name (a super call) and adds its own part. */
#include <stdio.h>

struct shape;
struct shape_ops {
    double (*area)(const struct shape *);
    void   (*describe)(const struct shape *);
};
struct shape {
    const struct shape_ops *ops;
    const char             *name;
    double                  a;           /* radius or side */
};

struct circle_ops {
    struct shape_ops base;               /* first member: base table */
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
    shape_describe(s);                   /* super call --- a direct call */
    const struct circle_ops *co = (const struct circle_ops *)s->ops;
    printf(", diameter %.2f", co->diameter(s));
}
static double square_area(const struct shape *s) { return s->a * s->a; }

static const struct circle_ops circle_ops = {
    .base     = { .area = circle_area, .describe = circle_describe },
    .diameter = circle_diameter,
};
static const struct shape_ops square_ops = {
    .area = square_area, .describe = shape_describe,   /* inherited */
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
