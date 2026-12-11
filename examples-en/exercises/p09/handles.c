/* Reference answer: handles --- hand out (slot, generation) handles instead of
   pointers. Freeing a slot bumps its generation, so a stale handle kept after
   the free is rejected on lookup. */
#include <stdint.h>
#include <stdio.h>

enum { SLOTS = 4 };

struct handle { uint32_t slot, gen; };

static struct {
    uint32_t gen;
    bool used;
    int value;
} pool[SLOTS];

bool h_alloc(int value, struct handle *out)
{
    for (uint32_t i = 0; i < SLOTS; i++)
        if (!pool[i].used) {
            pool[i].used = true;
            pool[i].value = value;
            *out = (struct handle){ i, pool[i].gen };
            return true;
        }
    return false;
}

int *h_get(struct handle h)
{
    if (h.slot >= SLOTS || !pool[h.slot].used || pool[h.slot].gen != h.gen)
        return nullptr;                 /* stale or invalid handle */
    return &pool[h.slot].value;
}

void h_free(struct handle h)
{
    if (h_get(h)) {
        pool[h.slot].used = false;
        pool[h.slot].gen++;             /* invalidate every old handle */
    }
}

int main(void)
{
    struct handle a, b;
    if (!h_alloc(10, &a))
        return 1;
    h_free(a);
    if (!h_alloc(20, &b))               /* reuses the same slot */
        return 1;
    int *pa = h_get(a), *pb = h_get(b);
    printf("same slot %d, old handle %s, new handle %d\n", a.slot == b.slot,
           pa ? "accepted" : "rejected", pb ? *pb : -1);
    return 0;
}
