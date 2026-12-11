/* 참고 답안: sum_ints --- 개수를 첫 인자로 받아 그만큼의 int 를 더한다.
   가변 인자 함수는 인자의 개수와 타입을 모르므로, 개수는 호출자가 알린다. */
#include <stdarg.h>
#include <stdio.h>

long sum_ints(int count, ...)
{
    va_list ap;
    va_start(ap);                       /* C23: 둘째 인자가 필요 없다 */
    long s = 0;
    for (int i = 0; i < count; i++)
        s += va_arg(ap, int);
    va_end(ap);                         /* va_start 마다 va_end 하나 */
    return s;
}

int main(void)
{
    printf("%ld %ld %ld\n", sum_ints(0), sum_ints(3, 1, 2, 3),
           sum_ints(4, 10, 20, 30, 'A'));   /* 'A' 는 int 다 */
    return 0;
}
