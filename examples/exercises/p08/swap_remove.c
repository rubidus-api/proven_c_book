/* 참고 답안: 배열의 구조체(SoA)에서 바꿔 지우기 --- 지울 자리에
   마지막 원소를 옮기고 길이를 줄인다. 모든 배열을 한 함수에서 함께 옮겨
   길이 불변식을 지킨다. */
#include <stddef.h>
#include <stdio.h>

enum { CAP = 8 };

struct particles {
    size_t n;
    float  x[CAP], y[CAP];
    int    id[CAP];
};

static bool add(struct particles *ps, int id, float x, float y)
{
    if (ps->n == CAP)
        return false;
    ps->x[ps->n] = x;
    ps->y[ps->n] = y;
    ps->id[ps->n] = id;
    ps->n++;
    return true;
}

/* 순서는 지키지 않는다 --- 마지막 원소의 색인이 i 로 바뀐다 */
static void swap_remove(struct particles *ps, size_t i)
{
    size_t last = ps->n - 1;
    ps->x[i] = ps->x[last];
    ps->y[i] = ps->y[last];
    ps->id[i] = ps->id[last];
    ps->n--;
}

int main(void)
{
    struct particles ps = { };
    for (int k = 0; k < 4; k++)
        add(&ps, 100 + k, (float)k, (float)-k);
    swap_remove(&ps, 1);                /* id 101 을 지운다 */
    for (size_t i = 0; i < ps.n; i++)
        printf("%s%d(%.0f,%.0f)", i ? " " : "", ps.id[i], (double)ps.x[i],
               (double)ps.y[i]);
    putchar('\n');
    return 0;
}
