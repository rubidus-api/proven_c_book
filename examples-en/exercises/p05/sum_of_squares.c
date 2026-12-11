/* Reference answer: sum_of_squares ---
   prototypes on top, definitions below main. */
#include <stdio.h>

/* prototype: such a worker exists somewhere */
int square(int n);
int sum_of_squares(int a, int b);

int main(void)
{
    printf("%d\n", sum_of_squares(3, 4));    /* 9 + 16 */
    printf("%d\n", sum_of_squares(-2, 5));   /* squaring removes the sign: 4 + 25 */
    return 0;
}

int sum_of_squares(int a, int b)
{
    return square(a) + square(b);     /* the prototype lets us call square below */
}

int square(int n)
{
    return n * n;
}
