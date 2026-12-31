#include <stdio.h>
#include <string.h>

enum { NAME_SIZE = 20 };

struct entry {
    int amount;
    char name[NAME_SIZE];
};

/* The larger amount comes first; between equal amounts, the name decides. */
bool comes_first(struct entry a, struct entry b)
{
    if (a.amount != b.amount) {
        return a.amount > b.amount;
    }
    return strcmp(a.name, b.name) < 0;
}

void sort_entries(struct entry list[], int count)
{
    for (int start = 0; start < count - 1; start++) {
        int first = start;

        for (int i = start + 1; i < count; i++) {
            if (comes_first(list[i], list[first])) {
                first = i;
            }
        }
        struct entry kept = list[start];
        list[start] = list[first];
        list[first] = kept;
    }
}

int main(void)
{
    struct entry list[] = {
        { 3500, "lunch" }, { 1200, "bus" }, { 8000, "book" }, { 1200, "apple" },
    };
    int count = sizeof list / sizeof list[0];

    sort_entries(list, count);
    for (int i = 0; i < count; i++) {
        printf("%6d  %s\n", list[i].amount, list[i].name);
    }
    return 0;
}
