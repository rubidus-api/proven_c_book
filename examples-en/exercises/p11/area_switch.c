/* Reference answer: when the kinds are closed, one enum and one switch. With no
   default, -Wswitch in -Wall points at the spot when a kind is added and its case
   forgotten. */
#include <stdio.h>

enum kind { CIRCLE, RECT, TRIANGLE };
struct shape { enum kind kind; double a, b; };

static double area(const struct shape *s)
{
    switch (s->kind) {                 /* no default --- on purpose */
    case CIRCLE:   return 3.14159 * s->a * s->a;
    case RECT:     return s->a * s->b;
    case TRIANGLE: return s->a * s->b / 2;
    }
    return 0;                          /* only for an invalid value */
}

/* a new operation is one more function */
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
