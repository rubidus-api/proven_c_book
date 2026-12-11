/* Reference answer: reverse_str --- reverse a string in place. */
#include <stdio.h>
#include <string.h>

void reverse_str(char *s)
{
    /* the terminator is not counted and does not move */
    size_t n = strlen(s);
    for (size_t i = 0; i < n / 2; i++) {
        char t = s[i];
        s[i] = s[n - 1 - i];
        s[n - 1 - i] = t;
    }
}

int main(void)
{
    char empty[] = "";
    char one[] = "a";
    char two[] = "ab";
    /* must be an array, not a pointer to a literal, to be changed */
    char word[] = "hello";

    reverse_str(empty);
    reverse_str(one);
    reverse_str(two);
    reverse_str(word);
    printf("[%s] [%s] [%s] [%s]\n", empty, one, two, word);
    return 0;
}
