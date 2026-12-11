/* 참고 답안: 실행 때 표를 짓는다 --- 기본값, 부모, 자기 칸 순서로 채우고, 빈칸이
   있는 종류는 내놓지 않는다. 다 지은 표는 const 포인터로만 내놓는다. */
#include <stdio.h>

struct ops { void (*write)(const char *); void (*flush)(void); };
/* parent -1: 없음 */
struct kind { const char *name; int parent; struct ops own; };

static void write_file(const char *s) { printf("  file write %s\n", s); }
static void flush_file(void)          { printf("  file flush\n"); }
static void write_gz(const char *s)   { printf("  gzip write %s\n", s); }
static void flush_nothing(void)       { }

enum { NKIND = 4 };
static const struct kind kinds[NKIND] = {          /* 자료로 들어온 목록 */
    /* 자식이 부모보다 먼저 와도 된다 */
    { "gzip-file", 1, { .write = write_gz } },
    { "file",     -1, { .write = write_file, .flush = flush_file } },
    { "broken",   -1, { .flush = flush_file } },   /* write 를 잊었다 */
    { "null",     -1, { .write = write_file } },
};
static struct ops tables[NKIND];
static bool built[NKIND], ok[NKIND];

static bool fill(int i, int depth)
{
    if (built[i]) return ok[i];
    if (depth > NKIND) return false;                       /* 순환을 끊는다 */
    struct ops t = { .flush = flush_nothing };             /* 1. 기본값 */
    if (kinds[i].parent >= 0) {
        if (!fill(kinds[i].parent, depth + 1)) return false;
        t = tables[kinds[i].parent];                       /* 2. 부모 */
    }
    if (kinds[i].own.write) t.write = kinds[i].own.write;  /* 3. 자기 칸 */
    if (kinds[i].own.flush) t.flush = kinds[i].own.flush;
    tables[i] = t;
    built[i] = true;
    ok[i] = t.write != nullptr && t.flush != nullptr;      /* 4. 검증 */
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
