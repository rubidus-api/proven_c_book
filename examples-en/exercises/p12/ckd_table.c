/* Reference answer: ckd_table ---
   allocate a table of rows × cols ints. If the size calculation overflows
   size_t, report failure instead of allocating a small wrapped size. */
#include <stdckdint.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int *make_table(size_t rows, size_t cols)
{
    size_t cells, bytes;
    if (ckd_mul(&cells, rows, cols))                /* too many cells */
        return nullptr;
    if (ckd_mul(&bytes, cells, sizeof(int)))        /* too many bytes */
        return nullptr;
    return malloc(bytes);                           /* bytes is the exact value */
}

int main(void)
{
    int *a = make_table(1000, 1000);
    printf("1000 x 1000: %s\n", a ? "allocated" : "refused");
    free(a);

    /* the product exceeds 2^64 ---
       plain multiplication would wrap to a small block */
    int *b = make_table(SIZE_MAX / 2, 3);
    printf("huge:        %s\n", b ? "allocated" : "refused");
    free(b);
    return 0;
}
