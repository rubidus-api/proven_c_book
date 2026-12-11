/* Reference answer: concat --- allocate and return a new string joining two
   strings. The lengths and the null's place are added with ckd_add so
   nothing wraps. */
#include <stdckdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *concat(const char *a, const char *b)
{
    size_t la = strlen(a), lb = strlen(b), size;
    if (ckd_add(&size, la, lb) || ckd_add(&size, size, 1))
        return nullptr;
    char *r = malloc(size);
    if (!r)
        return nullptr;
    memcpy(r, a, la);
    memcpy(r + la, b, lb + 1);              /* including b's null */
    return r;
}

int main(void)
{
    char *s = concat("hello, ", "world");
    if (!s)
        return 1;
    printf("%s (%zu)\n", s, strlen(s));
    free(s);
    return 0;
}
