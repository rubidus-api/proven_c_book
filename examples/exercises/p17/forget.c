#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { BUCKETS = 8 };

struct item {
    struct item *next;
    int times;
    char name[];
};

unsigned bucket_of(const char *name)
{
    unsigned h = 2166136261u;

    for (int i = 0; name[i] != '\0'; i++) {
        h = (h ^ (unsigned char)name[i]) * 16777619u;
    }
    return h % BUCKETS;
}

bool add(struct item *table[BUCKETS], const char *name)
{
    size_t size = strlen(name) + 1;
    struct item *made = malloc(sizeof *made + size);
    struct item **link = &table[bucket_of(name)];

    if (made == nullptr) {
        return false;
    }
    *made = (struct item){ .next = *link, .times = 1 };
    memcpy(made->name, name, size);
    *link = made;
    return true;
}

// [excerpt forget]
/* Takes the item with this name out of the table and gives it back. */
bool forget(struct item *table[BUCKETS], const char *name)
{
    struct item **link = &table[bucket_of(name)];

    while (*link != nullptr && strcmp((*link)->name, name) != 0) {
        link = &(*link)->next;
    }
    if (*link == nullptr) {
        return false;
    }
    struct item *gone = *link;
    *link = gone->next;
    free(gone);
    return true;
}
// [/excerpt]

int main(void)
{
    struct item *table[BUCKETS] = { 0 };
    bool ok = add(table, "bus") && add(table, "cake");

    printf("forget bus:  %d\n", forget(table, "bus"));
    printf("forget bus:  %d\n", forget(table, "bus"));
    printf("forget cake: %d\n", forget(table, "cake"));
    return ok ? 0 : 1;
}
