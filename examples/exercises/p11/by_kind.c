/* 참고 답안: 같은 종류끼리 모아 부른다. 종류마다 색인 목록을 만들고, 목록마다 그
   종류의 함수를 직접 부른다. 표를 거친 합과 같은지 검산한다. */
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
    for (size_t i = 0; i < N; i++)                   /* 종류가 뒤섞여 있다 */
        objs[i] = (struct obj){ .kind = rand() % NKINDS, .a = (double)(i % 7) };

    double by_table = 0;                             /* 종류마다 다른 곳으로 뛴다 */
    for (size_t i = 0; i < N; i++)
        by_table += area_of[objs[i].kind](&objs[i]);

    for (size_t i = 0; i < N; i++)                   /* 한 번 훑어 색인을 모은다 */
        list[objs[i].kind][len[objs[i].kind]++] = i;
    double grouped = 0;
    for (size_t j = 0; j < len[CIRCLE]; j++)         /* 직접 호출, 늘 같은 갈래 */
        grouped += circle_area(&objs[list[CIRCLE][j]]);
    for (size_t j = 0; j < len[SQUARE]; j++)
        grouped += square_area(&objs[list[SQUARE][j]]);

    printf("circles %zu, squares %zu\n", len[CIRCLE], len[SQUARE]);
    printf("same sum: %s (%.0f)\n", by_table == grouped ? "yes" : "no", grouped);
    return 0;
}
