/* 참고 답안: sort_names --- 문자열 포인터의 배열을 qsort 로 정렬한다.
   qsort 는 *원소를 가리키는 포인터*를 넘기므로, 원소가 char * 이면
   비교 함수가 받는 것은 char ** 다 --- 한 층을 벗겨 strcmp 에 넘긴다. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cmp_str(const void *a, const void *b)
{
    const char *const *x = a;
    const char *const *y = b;
    return strcmp(*x, *y);
}

int main(void)
{
    const char *names[] = { "pear", "apple", "fig", "banana" };
    size_t n = sizeof names / sizeof names[0];
    qsort(names, n, sizeof names[0], cmp_str);
    for (size_t i = 0; i < n; i++)
        printf("%s ", names[i]);
    printf("\n");
    return 0;
}
