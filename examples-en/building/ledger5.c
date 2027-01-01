#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { BUCKETS = 8, NAME_SIZE = 20, MAX_AMOUNT = 1000000 };
enum state { BEFORE, DIGITS, GAP, NAME };

struct entry {
    int amount;
    char name[NAME_SIZE];
};

// [excerpt item]
struct item {
    struct item *next;                    /* the next one in the same bucket */
    long long total;
    int times;
    char name[];
};

struct table {
    struct item *buckets[BUCKETS];        /* owns every item */
    int count;
};
// [/excerpt]

/* Splits "3500 lunch" into an amount and a name.
   Returns false, and leaves *out alone, when the line does not have that shape. */
bool split(const char *line, struct entry *out)
{
    enum state now = BEFORE;
    struct entry read = { 0 };
    int length = 0;

    for (int i = 0; line[i] != '\0' && line[i] != '\n'; i++) {
        char c = line[i];
        bool digit = c >= '0' && c <= '9';

        switch (now) {
        case BEFORE:
            if (digit) {
                read.amount = c - '0';
                now = DIGITS;
            } else if (c != ' ') {
                return false;             /* "tea 3500" */
            }
            break;
        case DIGITS:
            if (c == ' ') {
                now = GAP;
            } else if (!digit) {
                return false;             /* "35x tea" */
            } else if (read.amount > (MAX_AMOUNT - (c - '0')) / 10) {
                return false;             /* more than MAX_AMOUNT */
            } else {
                read.amount = read.amount * 10 + (c - '0');
            }
            break;
        case GAP:
            if (c != ' ') {
                read.name[0] = c;
                length = 1;
                now = NAME;
            }
            break;
        case NAME:
            if (length == NAME_SIZE - 1) {
                return false;             /* no room for the end mark */
            }
            read.name[length] = c;
            length++;
            break;
        }
    }
    if (now != NAME) {
        return false;                     /* "900": the line ended too early */
    }
    *out = read;
    return true;
}

// [excerpt find]
unsigned bucket_of(const char *name)
{
    unsigned h = 2166136261u;

    for (int i = 0; name[i] != '\0'; i++) {
        h = (h ^ (unsigned char)name[i]) * 16777619u;
    }
    return h % BUCKETS;
}

/* Returns the item with this name, making it if there is none. Null when out of memory. */
struct item *find_or_add(struct table *t, const char *name)
{
    struct item **link = &t->buckets[bucket_of(name)];

    while (*link != nullptr) {
        if (strcmp((*link)->name, name) == 0) {
            return *link;
        }
        link = &(*link)->next;
    }

    size_t size = strlen(name) + 1;       /* the end mark too */
    struct item *made = malloc(sizeof *made + size);

    if (made == nullptr) {
        return nullptr;
    }
    *made = (struct item){ 0 };
    memcpy(made->name, name, size);
    *link = made;
    t->count++;
    return made;
}
// [/excerpt]

// [excerpt show]
/* Prints the items, largest total first. Returns false when out of memory. */
bool show(const struct table *t)
{
    if (t->count == 0) {
        return true;
    }

    struct item **order = malloc((size_t)t->count * sizeof *order);
    int n = 0;

    if (order == nullptr) {
        return false;
    }
    for (int b = 0; b < BUCKETS; b++) {
        for (struct item *it = t->buckets[b]; it != nullptr; it = it->next) {
            order[n] = it;                /* borrowed: the table still owns it */
            n++;
        }
    }
    for (int start = 0; start < n; start++) {
        int first = start;

        for (int i = start + 1; i < n; i++) {
            if (order[i]->total > order[first]->total) {
                first = i;
            }
        }
        struct item *kept = order[start];
        order[start] = order[first];
        order[first] = kept;

        printf("%-10s %6lld %2d ", order[start]->name, order[start]->total, order[start]->times);
        for (long long i = 0; i < order[start]->total / 1000; i++) {
            printf("*");
        }
        printf("\n");
    }
    free(order);                          /* the array, not the items */
    return true;
}

void clear(struct table *t)
{
    for (int b = 0; b < BUCKETS; b++) {
        while (t->buckets[b] != nullptr) {
            struct item *gone = t->buckets[b];
            t->buckets[b] = gone->next;
            free(gone);
        }
    }
    t->count = 0;
}
// [/excerpt]

// [excerpt main]
int main(void)
{
    struct table t = { 0 };
    char line[100];
    bool ok = true;

    while (ok && fgets(line, sizeof line, stdin)) {
        struct entry read;

        if (!split(line, &read)) {
            line[strcspn(line, "\n")] = '\0';    /* the last line may have no newline */
            printf("cannot read: %s\n", line);
            continue;
        }
        struct item *it = find_or_add(&t, read.name);
        if (it == nullptr) {
            ok = false;
        } else {
            it->total += read.amount;
            it->times++;
        }
    }
    ok = show(&t) && ok;
    clear(&t);
    if (!ok) {
        printf("out of memory\n");
    }
    return ok ? 0 : 1;
}
// [/excerpt]
