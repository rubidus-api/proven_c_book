#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { BUCKETS = 256, WORD_SIZE = 40, SHOW = 3 };

struct word {
    struct word *next;
    int times;
    char text[];
};

struct table {
    struct word *buckets[BUCKETS];        /* owns every word */
    int count;
};

unsigned bucket_of(const char *s)
{
    unsigned h = 2166136261u;

    for (int i = 0; s[i] != '\0'; i++) {
        h = (h ^ (unsigned char)s[i]) * 16777619u;
    }
    return h % BUCKETS;
}

bool count_word(struct table *t, const char *text)
{
    struct word **link = &t->buckets[bucket_of(text)];

    while (*link != nullptr) {
        if (strcmp((*link)->text, text) == 0) {
            (*link)->times++;
            return true;
        }
        link = &(*link)->next;
    }

    size_t size = strlen(text) + 1;
    struct word *made = malloc(sizeof *made + size);

    if (made == nullptr) {
        return false;
    }
    *made = (struct word){ .times = 1 };
    memcpy(made->text, text, size);
    *link = made;
    t->count++;
    return true;
}

/* Reads one word of small letters. Returns false at the end of the input. */
bool read_word(char out[WORD_SIZE])
{
    int length = 0;
    int c = getchar();

    while (c != EOF) {
        if (c >= 'A' && c <= 'Z') {
            c = c - 'A' + 'a';            /* the letters are in a row in ASCII */
        }
        if (c >= 'a' && c <= 'z') {
            if (length < WORD_SIZE - 1) {  /* the rest of a very long word is dropped */
                out[length] = (char)c;
                length++;
            }
        } else if (length > 0) {
            break;
        }
        c = getchar();
    }
    out[length] = '\0';
    return length > 0;
}

/* More times first; between equals, in order of the letters. */
bool goes_first(const struct word *a, const struct word *b)
{
    return a->times != b->times ? a->times > b->times : strcmp(a->text, b->text) < 0;
}

bool show(const struct table *t)
{
    if (t->count == 0) {
        return true;
    }

    const struct word **order = malloc((size_t)t->count * sizeof *order);
    int n = 0;

    if (order == nullptr) {
        return false;
    }
    for (int b = 0; b < BUCKETS; b++) {
        for (const struct word *w = t->buckets[b]; w != nullptr; w = w->next) {
            order[n] = w;
            n++;
        }
    }
    for (int start = 0; start < n && start < SHOW; start++) {
        for (int i = start + 1; i < n; i++) {
            if (goes_first(order[i], order[start])) {
                const struct word *kept = order[start];
                order[start] = order[i];
                order[i] = kept;
            }
        }
        printf("%3d %s\n", order[start]->times, order[start]->text);
    }
    free(order);
    return true;
}

int main(void)
{
    struct table t = { 0 };
    char word[WORD_SIZE];
    bool ok = true;

    while (ok && read_word(word)) {
        ok = count_word(&t, word);
    }
    ok = show(&t) && ok;
    for (int b = 0; b < BUCKETS; b++) {
        while (t.buckets[b] != nullptr) {
            struct word *gone = t.buckets[b];
            t.buckets[b] = gone->next;
            free(gone);
        }
    }
    return ok ? 0 : 1;
}
