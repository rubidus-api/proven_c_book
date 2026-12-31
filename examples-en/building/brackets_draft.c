#include <stdio.h>

/* Counts instead of remembering. */
bool balanced(const char *text)
{
    int depth = 0;

    for (int i = 0; text[i] != '\0'; i++) {
        if (text[i] == '(' || text[i] == '[') {
            depth++;
        } else if (text[i] == ')' || text[i] == ']') {
            depth--;
        }
    }
    return depth == 0;
}

int main(void)
{
    printf("(a[1])  %s\n", balanced("(a[1])") ? "balanced" : "broken");
    printf("(a[1)]  %s\n", balanced("(a[1)]") ? "balanced" : "broken");
    printf(")(      %s\n", balanced(")(") ? "balanced" : "broken");
    return 0;
}
