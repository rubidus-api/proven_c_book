/* Reference answer: plant the witnesses first. For a common word-count defect
   (the last word is not counted unless a space follows it), the same four
   witnesses are run against the defective and the fixed version. On the
   defective one only the witness aimed at that defect may fail. */
#include <stdio.h>

static size_t count_buggy(const char *s)        /* counts only on reaching a space */
{
    size_t n = 0;
    bool in = false;
    for (; *s; s++) {
        if (*s == ' ') { if (in) n++; in = false; }
        else in = true;
    }
    return n;                                   /* forgets a word still open at the end */
}

static size_t count_fixed(const char *s)        /* counts when a word starts */
{
    size_t n = 0;
    bool in = false;
    for (; *s; s++) {
        if (*s == ' ') in = false;
        else if (!in) { in = true; n++; }
    }
    return n;
}

struct witness { const char *why, *input; size_t want; };
static const struct witness W[] = {
    { "an empty line has 0 words",                 "",            0 },
    { "only spaces is 0 words",              "   ",         0 },
    { "doubled spaces add no word", "a  b ",      2 },
    { "★ the last word counts with no space after it", "one two", 2 },
};

static int run(const char *name, size_t (*count)(const char *))
{
    int failed = 0;
    printf("[%s]\n", name);
    for (size_t i = 0; i < sizeof W / sizeof W[0]; i++) {
        size_t got = count(W[i].input);
        bool ok = got == W[i].want;
        printf("  %s %s (got %zu, want %zu)\n", ok ? "ok  " : "FAIL", W[i].why, got, W[i].want);
        failed += !ok;
    }
    return failed;
}

int main(void)
{
    int a = run("defective version", count_buggy);
    int b = run("fixed version", count_fixed);
    printf("failing witnesses: defective %d, fixed %d\n", a, b);
    return b == 0 && a == 1 ? 0 : 1;
}
