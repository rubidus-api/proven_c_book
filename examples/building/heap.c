#include <stdio.h>

enum { HEAP_MAX = 16 };

struct heap {
    int items[HEAP_MAX];
    int count;
};

void swap(int *a, int *b)
{
    int kept = *a;
    *a = *b;
    *b = kept;
}

// [excerpt promise]
/* The promise: no item is larger than its parent. */
bool is_heap(const struct heap *h)
{
    for (int i = 1; i < h->count; i++) {
        if (h->items[(i - 1) / 2] < h->items[i]) {
            return false;
        }
    }
    return true;
}
// [/excerpt]

// [excerpt put]
bool put(struct heap *h, int value)
{
    if (h->count == HEAP_MAX) {
        return false;
    }
    int i = h->count;

    h->items[i] = value;
    h->count++;
    while (i > 0 && h->items[(i - 1) / 2] < h->items[i]) {     /* rise */
        swap(&h->items[(i - 1) / 2], &h->items[i]);
        i = (i - 1) / 2;
    }
    return true;
}
// [/excerpt]

// [excerpt take]
bool take_largest(struct heap *h, int *out)
{
    if (h->count == 0) {
        return false;
    }
    *out = h->items[0];
    h->count--;
    h->items[0] = h->items[h->count];

    int i = 0;
    while (2 * i + 1 < h->count) {                             /* sink */
        int child = 2 * i + 1;

        if (child + 1 < h->count && h->items[child + 1] > h->items[child]) {
            child++;
        }
        if (h->items[i] >= h->items[child]) {
            break;
        }
        swap(&h->items[i], &h->items[child]);
        i = child;
    }
    return true;
}
// [/excerpt]

// [excerpt main]
int main(void)
{
    const int values[] = { 4, 9, 2, 7, 1, 8, 3 };
    struct heap h = { 0 };
    int value = 0;

    for (int i = 0; i < 7; i++) {
        put(&h, values[i]);
        printf("put %d:", values[i]);
        for (int k = 0; k < h.count; k++) {
            printf(" %d", h.items[k]);
        }
        printf("%s\n", is_heap(&h) ? "" : "   promise broken");
    }
    printf("take:");
    while (take_largest(&h, &value)) {
        printf(" %d%s", value, is_heap(&h) ? "" : "!");
    }
    printf("\n");
    return 0;
}
// [/excerpt]
