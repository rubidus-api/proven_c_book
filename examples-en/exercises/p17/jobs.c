#include <stdio.h>

enum { HEAP_MAX = 16 };

struct job {
    int urgency;
    int number;                           /* the order of arrival */
    const char *name;
};

struct heap {
    struct job items[HEAP_MAX];
    int count;
    int arrived;
};

/* The more urgent goes first; between equals, the one that came first. */
bool goes_first(const struct job *a, const struct job *b)
{
    if (a->urgency != b->urgency) {
        return a->urgency > b->urgency;
    }
    return a->number < b->number;
}

void swap(struct job *a, struct job *b)
{
    struct job kept = *a;
    *a = *b;
    *b = kept;
}

bool put(struct heap *h, int urgency, const char *name)
{
    if (h->count == HEAP_MAX) {
        return false;
    }
    int i = h->count;

    h->items[i] = (struct job){ urgency, h->arrived, name };
    h->count++;
    h->arrived++;
    while (i > 0 && goes_first(&h->items[i], &h->items[(i - 1) / 2])) {
        swap(&h->items[i], &h->items[(i - 1) / 2]);
        i = (i - 1) / 2;
    }
    return true;
}

bool take(struct heap *h, struct job *out)
{
    if (h->count == 0) {
        return false;
    }
    *out = h->items[0];
    h->count--;
    h->items[0] = h->items[h->count];
    for (int i = 0; 2 * i + 1 < h->count;) {
        int child = 2 * i + 1;

        if (child + 1 < h->count && goes_first(&h->items[child + 1], &h->items[child])) {
            child++;
        }
        if (!goes_first(&h->items[child], &h->items[i])) {
            break;
        }
        swap(&h->items[i], &h->items[child]);
        i = child;
    }
    return true;
}

int main(void)
{
    struct heap h = { 0 };
    struct job next;

    put(&h, 1, "clean the desk");
    put(&h, 3, "answer the phone");
    put(&h, 2, "write to Ann");
    put(&h, 3, "open the door");
    put(&h, 2, "buy bread");
    while (take(&h, &next)) {
        printf("%d %s\n", next.urgency, next.name);
    }
    return 0;
}
