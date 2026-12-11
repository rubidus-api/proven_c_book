/* Reference answer: sum_ints --- take the count as the first argument and add that
   many ints. A variadic function knows neither the number nor the types of its
   arguments, so the caller states the count. */
#include <stdarg.h>
#include <stdio.h>

long sum_ints(int count, ...)
{
    va_list ap;
    va_start(ap);                       /* C23: no second argument needed */
    long s = 0;
    for (int i = 0; i < count; i++)
        s += va_arg(ap, int);
    va_end(ap);                         /* one va_end per va_start */
    return s;
}

int main(void)
{
    printf("%ld %ld %ld\n", sum_ints(0), sum_ints(3, 1, 2, 3),
           sum_ints(4, 10, 20, 30, 'A'));   /* 'A' is an int */
    return 0;
}
