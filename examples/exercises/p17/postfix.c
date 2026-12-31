#include <stdio.h>

enum { STACK_MAX = 100 };

struct stack {
    int items[STACK_MAX];
    int count;
};

bool push(struct stack *s, int value)
{
    if (s->count == STACK_MAX) {
        return false;
    }
    s->items[s->count] = value;
    s->count++;
    return true;
}

bool pop(struct stack *s, int *out)
{
    if (s->count == 0) {
        return false;
    }
    s->count--;
    *out = s->items[s->count];
    return true;
}

/* Works out "3 4 + 2 *". Returns false when the text is not a whole calculation. */
bool calculate(const char *text, int *out)
{
    struct stack values = { 0 };

    for (int i = 0; text[i] != '\0'; i++) {
        char c = text[i];
        int a = 0;
        int b = 0;

        if (c == ' ') {
            continue;
        }
        if (c >= '0' && c <= '9') {
            if (!push(&values, c - '0')) {
                return false;
            }
            continue;
        }
        if (!pop(&values, &b) || !pop(&values, &a)) {
            return false;                 /* not enough numbers */
        }
        if (c == '+') {
            push(&values, a + b);         /* two came out: there is room */
        } else if (c == '-') {
            push(&values, a - b);
        } else if (c == '*') {
            push(&values, a * b);
        } else {
            return false;
        }
    }
    return pop(&values, out) && values.count == 0;
}

int main(void)
{
    const char *const tests[] = { "3 4 + 2 *", "9 2 - 3 -", "3 +", "3 4", "" };

    for (int i = 0; i < 5; i++) {
        int answer = 0;

        if (calculate(tests[i], &answer)) {
            printf("%-10s = %d\n", tests[i], answer);
        } else {
            printf("%-10s ? not a calculation\n", tests[i]);
        }
    }
    return 0;
}
