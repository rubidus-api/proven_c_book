/* Reference answer: col_sums --- takes a table whose shape is set at run time. */
#include <stdio.h>
#include <stddef.h>

void col_sums(size_t rows, size_t cols, const int g[rows][cols], long out[cols])
{
    for (size_t c = 0; c < cols; c++)
        out[c] = 0;
    /* walk in row order --- the order it lies in memory */
    for (size_t r = 0; r < rows; r++)
        for (size_t c = 0; c < cols; c++)
            out[c] += g[r][c];
}

static void show(const char *label, size_t cols, const long out[cols])
{
    printf("%s:", label);
    for (size_t c = 0; c < cols; c++)
        printf(" %ld", out[c]);
    printf("\n");
}

int main(void)
{
    const int wide[2][3] = {{1, 2, 3}, {10, 20, 30}};
    const int tall[3][2] = {{1, 2}, {3, 4}, {5, 6}};
    long s3[3];
    long s2[2];

    col_sums(2, 3, wide, s3);               /* the same function takes 2x3 */
    col_sums(3, 2, tall, s2);               /* and 3x2 */
    show("2x3", 3, s3);
    show("3x2", 2, s2);
    return 0;
}
