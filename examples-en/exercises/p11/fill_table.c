/* Reference answer: build tables at run time --- fill with defaults, then the
   parent, then the kind's own slots; a kind with an empty slot is not published.
   Finished tables are handed out only as const pointers. */
#include <stdio.h>

struct ops { void (*write)(const char *); void (*flush)(void); };
/* parent -1: none */
struct kind { const char *name; int parent; struct ops own; };

static void write_file(const char *s) { printf("  file write %s\n", s); }
static void flush_file(void)          { printf("  file flush\n"); }
static void write_gz(const char *s)   { printf("  gzip write %s\n", s); }
static void flush_nothing(void)       { }

enum { NKIND = 4 };
static const struct kind kinds[NKIND] = {          /* the list arrives as data */
    { "gzip-file", 1, { .write = write_gz } },     /* child may come first */
    { "file",     -1, { .write = write_file, .flush = flush_file } },
    { "broken",   -1, { .flush = flush_file } },   /* forgot write */
    { "null",     -1, { .write = write_file } },
};
static struct ops tables[NKIND];
static bool built[NKIND], ok[NKIND];

static bool fill(int i, int depth)
{
    if (built[i]) return ok[i];
    if (depth > NKIND) return false;                       /* break cycles */
    struct ops t = { .flush = flush_nothing };             /* 1. defaults */
    if (kinds[i].parent >= 0) {
        if (!fill(kinds[i].parent, depth + 1)) return false;
        t = tables[kinds[i].parent];                       /* 2. parent */
    }
    if (kinds[i].own.write) t.write = kinds[i].own.write;  /* 3. own slots */
    if (kinds[i].own.flush) t.flush = kinds[i].own.flush;
    tables[i] = t;
    built[i] = true;
    ok[i] = t.write != nullptr && t.flush != nullptr;      /* 4. validate */
    return ok[i];
}

static const struct ops *table_for(int i)
{
    return fill(i, 0) ? &tables[i] : nullptr;
}

int main(void)
{
    for (int i = 0; i < NKIND; i++) {
        const struct ops *t = table_for(i);
        printf("%-9s %s\n", kinds[i].name, t ? "published" : "rejected");
        if (t) { t->write("x"); t->flush(); }
    }
    return 0;
}
