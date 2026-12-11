/* Reference answer: trim --- strip leading and trailing white space in place.
   Pass the value to isspace converted to unsigned char. */
#include <ctype.h>
#include <stdio.h>
#include <string.h>

char *trim(char *s)
{
    while (isspace((unsigned char)*s))
        s++;
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1]))
        n--;
    s[n] = '\0';
    return s;
}

int main(void)
{
    char a[] = "  \t hello world \n";
    char b[] = "   ";
    printf("[%s] [%s]\n", trim(a), trim(b));
    return 0;
}
