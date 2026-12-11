/* Reference answer: call objects grouped by kind. Build an index list per kind
   and call that kind's function directly for each list. Check that the sum equals
   the one computed through the table. */
#include <stdio.h>
#include <stdlib.h>

enum kind { CIRCLE, SQUARE, NKINDS };
struct obj { enum kind kind; double a; };

static double circle_area(const struct obj *o) { return 3.0 * o->a * o->a; }
static double square_area(const struct obj *o) { return o->a * o->a; }
typedef double area_fn(const struct obj *);
static area_fn *const area_of[NKINDS] = { circle_area, square_area };

enum { N = 1000 };

int main(void)
{
    static struct obj objs[N];
    static size_t list[NKINDS][N];
    size_t len[NKINDS] = { 0 };
    srand(1);
    for (size_t i = 0; i < N; i++)                   /* kinds are shuffled */
        objs[i] = (struct obj){ .kind = rand() % NKINDS, .a = (double)(i % 7) };

    double by_table = 0;                             /* jumps differ per object */
    for (size_t i = 0; i < N; i++)
        by_table += area_of[objs[i].kind](&objs[i]);

    for (size_t i = 0; i < N; i++)                   /* one pass to group */
        list[objs[i].kind][len[objs[i].kind]++] = i;
    double grouped = 0;
    for (size_t j = 0; j < len[CIRCLE]; j++)         /* direct calls, same branch */
        grouped += circle_area(&objs[list[CIRCLE][j]]);
    for (size_t j = 0; j < len[SQUARE]; j++)
        grouped += square_area(&objs[list[SQUARE][j]]);

    printf("circles %zu, squares %zu\n", len[CIRCLE], len[SQUARE]);
    printf("same sum: %s (%.0f)\n", by_table == grouped ? "yes" : "no", grouped);
    return 0;
}
