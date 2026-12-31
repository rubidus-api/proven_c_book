#include <stdio.h>

enum { STACK_MAX = 8 };

struct stack {
    char items[STACK_MAX];
    int count;
};

bool push(struct stack *s, char c)
{
    if (s->count == STACK_MAX) {
        return false;
    }
    s->items[s->count] = c;
    s->count++;
    return true;
}

bool pop(struct stack *s, char *out)
{
    if (s->count == 0) {
        return false;
    }
    s->count--;
    *out = s->items[s->count];
    return true;
}

bool pair(char open, char close)
{
    return (open == '(' && close == ')') || (open == '[' && close == ']')
        || (open == '{' && close == '}');
}

/* Says in words whether the brackets in text match. */
const char *check(const char *text)
{
    struct stack open = { 0 };

    for (int i = 0; text[i] != '\0'; i++) {
        char c = text[i];
        char last = 0;

        if (c == '(' || c == '[' || c == '{') {
            if (!push(&open, c)) {
                return "too deep";
            }
        } else if (c == ')' || c == ']' || c == '}') {
            if (!pop(&open, &last)) {
                return "closed without opening";
            }
            if (!pair(last, c)) {
                return "wrong pair";
            }
        }
    }
    return open.count == 0 ? "balanced" : "never closed";
}

int main(void)
{
    const char *tests[] = { "a[(i + 1) * 2]", "(a[1)]", ")(", "((", "", "(((((((((" };

    for (size_t i = 0; i < sizeof tests / sizeof tests[0]; i++) {
        printf("%-16s %s\n", tests[i], check(tests[i]));
    }
    return 0;
}
