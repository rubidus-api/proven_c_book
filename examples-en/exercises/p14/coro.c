/* Reference answer: a stackless coroutine. The state number lives in a struct
   and switch resumes from it, so local variables do not survive --- every value
   needed across a resume lives in the struct. It stops only where it yields by
   itself. */
#include <stdio.h>

struct tok { int state; const char *p; const char *start; };   /* what must survive a yield */

/* returns the next word length, 0 at the end; the word is start + length */
static int next_word(struct tok *t)
{
    switch (t->state) {
    case 0:
        while (*t->p) {
            while (*t->p == ' ') t->p++;
            if (*t->p == '\0') break;
            t->start = t->p;
            while (*t->p && *t->p != ' ') t->p++;
            t->state = 1;
            return (int)(t->p - t->start);        /* yield: the next call resumes at case 1 */
    case 1:;
        }
        t->state = 2;
        [[fallthrough]];
    case 2:
        return 0;
    }
    return 0;
}

int main(void)
{
    struct tok a = { 0, "two coroutines take turns", nullptr };
    struct tok b = { 0, "without any thread", nullptr };
    int na, nb;
    do {                                            /* the two take turns, never running at the same moment */
        na = next_word(&a);
        if (na) printf("A: %.*s\n", na, a.start);
        nb = next_word(&b);
        if (nb) printf("  B: %.*s\n", nb, b.start);
    } while (na || nb);
    return 0;
}
