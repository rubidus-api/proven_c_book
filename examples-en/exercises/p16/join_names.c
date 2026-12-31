#include <stdio.h>
#include <string.h>

enum { NAME_SIZE = 20 };

struct entry {
    int amount;
    char name[NAME_SIZE];
};

bool comes_first(struct entry a, struct entry b)
{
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

/* list must be in order of name. Returns how many entries are left. */
int join(struct entry list[], int count)
{
    int kept = 0;

    for (int i = 0; i < count; i++) {
        if (kept > 0 && strcmp(list[kept - 1].name, list[i].name) == 0) {
            list[kept - 1].amount += list[i].amount;
        } else {
            list[kept] = list[i];
            kept++;
        }
    }
    return kept;
}

int main(void)
{
    struct entry list[] = {
        { 3500, "lunch" }, { 1200, "bus" }, { 4000, "lunch" },
    };
    int count = sizeof list / sizeof list[0];

    sort_entries(list, count);
    count = join(list, count);
    for (int i = 0; i < count; i++) {
        printf("%6d  %s\n", list[i].amount, list[i].name);
    }
    return 0;
}
