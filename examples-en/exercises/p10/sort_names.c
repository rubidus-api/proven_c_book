/* Reference answer: sort_names --- sort an array of string pointers with qsort.
   qsort passes *pointers to the elements*, so when the elements are char *,
   the comparator receives char ** --- strip one level and pass it to strcmp. */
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
