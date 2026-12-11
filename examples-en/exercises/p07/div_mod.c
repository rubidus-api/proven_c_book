/* Reference answer: div_mod ---
   write both results into the slots passed by address. */
#include <stdio.h>

void div_mod(int a, int b, int *q, int *r)
{
    *q = a / b;                 /* write through to the caller's variable */
    *r = a % b;
}

int main(void)
{
    int q = 0;
    int r = 0;

    div_mod(17, 5, &q, &r);
    printf("17 / 5: q=%d r=%d\n", q, r);

    /* the quotient is truncated toward 0: -3, remainder -2 */
    div_mod(-17, 5, &q, &r);
    printf("-17 / 5: q=%d r=%d\n", q, r);
    return 0;
}
