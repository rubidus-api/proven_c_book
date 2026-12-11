/* 참고 답안: trim --- 문자열 앞뒤의 공백을 제자리에서 걷어 낸다.
   isspace 에는 unsigned char 로 바꿔 넘긴다. */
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
