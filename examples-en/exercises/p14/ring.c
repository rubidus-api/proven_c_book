/* Reference answer: a ring buffer of fixed size. Both push and pop copy the
   value, and a full ring refuses rather than overwrites. No pointer into a slot
   leaves the ring. */
#include <stdio.h>

enum { CAP = 4 };
struct ring { int slot[CAP]; size_t head, count; };       /* head: the next slot to pop */

[[nodiscard]] static bool ring_push(struct ring *r, const int *v)
{
    if (r->count == CAP) return false;                    /* full: report it */
    r->slot[(r->head + r->count) % CAP] = *v;
    r->count++;
    return true;
}
[[nodiscard]] static bool ring_pop(struct ring *r, int *out)
{
    if (r->count == 0) return false;
    *out = r->slot[r->head];
    r->head = (r->head + 1) % CAP;
    r->count--;
    return true;
}

int main(void)
{
    struct ring r = { .head = 0, .count = 0 };
    for (int v = 1; v <= 5; v++)
        printf("push %d: %s\n", v, ring_push(&r, &v) ? "ok" : "full, refused");
    int out;
    for (int i = 0; i < 2; i++)
        if (ring_pop(&r, &out)) printf("pop -> %d\n", out);
    for (int v = 6; v <= 7; v++)
        printf("push %d: %s\n", v, ring_push(&r, &v) ? "ok" : "full, refused");
    while (ring_pop(&r, &out)) printf("pop -> %d\n", out);
    return 0;
}
