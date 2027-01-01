/* Growing a borrowed block --- receive the result in another variable first */
#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    size_t capacity = 2, count = 0;
    int *values = malloc(capacity * sizeof *values);
    if (!values) return 1;

    for (int n = 1; n <= 10; n++) {
        if (count == capacity) {
            size_t bigger = capacity * 2;
            int *moved = realloc(values, bigger * sizeof *moved);
            if (!moved) {           /* on failure values is still alive */
                free(values);
                return 1;
            }
            values = moved;         /* it worked; the old address is no longer used */
            capacity = bigger;
            printf("grew to %zu slots\n", capacity);
        }
        values[count++] = n * n;
    }

    printf("%zu values:", count);
    for (size_t i = 0; i < count; i++)
        printf(" %d", values[i]);
    putchar('\n');

    free(values);
    return 0;
}
