#include <stdio.h>
#include <string.h>

enum { NAME_SIZE = 20 };

struct entry {
    int amount;
    char name[NAME_SIZE];
};

bool larger_first(struct entry a, struct entry b)
{
    if (a.amount != b.amount) {
        return a.amount > b.amount;
    }
    return strcmp(a.name, b.name) < 0;
}

bool name_first(struct entry a, struct entry b)
{
    int order = strcmp(a.name, b.name);

    return order != 0 ? order < 0 : a.amount > b.amount;
}

void sort_entries(struct entry list[], int count, bool by_name)
{
    for (int start = 0; start < count - 1; start++) {
        int first = start;

        for (int i = start + 1; i < count; i++) {
            if (by_name ? name_first(list[i], list[first])
                        : larger_first(list[i], list[first])) {
                first = i;
            }
        }
        struct entry kept = list[start];
        list[start] = list[first];
        list[first] = kept;
    }
}

void print_entries(const struct entry list[], int count)
{
    for (int i = 0; i < count; i++) {
        printf("%6d  %s\n", list[i].amount, list[i].name);
    }
}

int main(void)
{
    struct entry list[] = {
        { 3500, "lunch" }, { 1200, "bus" }, { 8000, "book" }, { 4000, "lunch" },
    };
    int count = sizeof list / sizeof list[0];

    sort_entries(list, count, true);
    print_entries(list, count);
    printf("\n");
    sort_entries(list, count, false);
    print_entries(list, count);
    return 0;
}
