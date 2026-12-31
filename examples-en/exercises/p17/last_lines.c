#include <stdio.h>
#include <string.h>

enum { KEEP = 3, LINE_SIZE = 80 };

struct lines {
    char items[KEEP][LINE_SIZE];
    int first;
    int count;
};

/* When it is full, the oldest line makes room. */
void put(struct lines *q, const char *line)
{
    if (q->count == KEEP) {
        q->first = (q->first + 1) % KEEP;
        q->count--;
    }
    snprintf(q->items[(q->first + q->count) % KEEP], LINE_SIZE, "%s", line);
    q->count++;
}

int main(void)
{
    struct lines last = { 0 };
    char line[LINE_SIZE];

    while (fgets(line, sizeof line, stdin)) {
        put(&last, line);
    }
    for (int i = 0; i < last.count; i++) {
        printf("%s", last.items[(last.first + i) % KEEP]);
    }
    return 0;
}
