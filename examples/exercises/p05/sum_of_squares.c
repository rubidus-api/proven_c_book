/* 참고 답안: sum_of_squares --- 원형은 위에, 정의는 main 아래에. */
#include <stdio.h>

int square(int n);                    /* 원형: 이런 일꾼이 어딘가에 있다 */
int sum_of_squares(int a, int b);

int main(void)
{
    printf("%d\n", sum_of_squares(3, 4));    /* 9 + 16 */
    printf("%d\n", sum_of_squares(-2, 5));   /* 제곱은 부호를 지운다: 4 + 25 */
    return 0;
}

int sum_of_squares(int a, int b)
{
    return square(a) + square(b);     /* 원형 덕에 아래의 square 를 부른다 */
}

int square(int n)
{
    return n * n;
}
