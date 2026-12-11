/* 참고 답안: 증인을 먼저 세운다. 낱말 세기의 흔한 결함(마지막 낱말 뒤에 공백이
   없으면 그 낱말을 세지 않는다)을 두고, 증인 넷을 결함 있는 판과 고친 판에 똑같이
   댄다. 결함 있는 판에서는 그 결함을 짚는 증인 하나만 울어야 한다. */
#include <stdio.h>

static size_t count_buggy(const char *s)        /* 공백을 만날 때만 센다 */
{
    size_t n = 0;
    bool in = false;
    for (; *s; s++) {
        if (*s == ' ') { if (in) n++; in = false; }
        else in = true;
    }
    return n;                                   /* 끝에 걸린 낱말을 잊는다 */
}

static size_t count_fixed(const char *s)        /* 낱말이 시작될 때 센다 */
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
