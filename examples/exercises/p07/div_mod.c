/* 참고 답안: div_mod --- 결과 둘을 주소로 받은 칸에 쓴다. */
#include <stdio.h>

void div_mod(int a, int b, int *q, int *r)
{
    *q = a / b;                 /* 주소를 따라가 부른 쪽의 변수에 쓴다 */
    *r = a % b;
}

int main(void)
{
    int q = 0;
    int r = 0;

    div_mod(17, 5, &q, &r);
    printf("17 / 5: q=%d r=%d\n", q, r);

    div_mod(-17, 5, &q, &r);    /* 몫은 0 쪽으로 버린다: -3, 나머지 -2 */
    printf("-17 / 5: q=%d r=%d\n", q, r);
    return 0;
}
