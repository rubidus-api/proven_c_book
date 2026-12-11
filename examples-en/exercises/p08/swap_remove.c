/* Reference answer: swap-remove in a structure of arrays --- move the last
   element into the hole and shrink the length. Moving every array in one
   function keeps the equal-length invariant. */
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

/* order is not kept --- the last element's index becomes i */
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
    swap_remove(&ps, 1);                /* remove id 101 */
    for (size_t i = 0; i < ps.n; i++)
        printf("%s%d(%.0f,%.0f)", i ? " " : "", ps.id[i], (double)ps.x[i],
               (double)ps.y[i]);
    putchar('\n');
    return 0;
}
