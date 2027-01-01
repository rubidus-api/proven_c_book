/* 바퀴를 끊는 두 낱말 --- break 는 루프를 나가고, continue 는 다음 바퀴로 간다 */
#include <stdio.h>

int main(void)
{
    /* break: 처음 만난 답에서 그만둔다 */
    int found = 0;
    for (int n = 20; n <= 30; n++) {
        if (n % 7 == 0) {
            found = n;
            break;                  /* 루프 밖, 바로 다음 문장으로 */
        }
        printf("looked at %d\n", n);
    }
    printf("first multiple of 7: %d\n\n", found);

    /* continue: 이번 것만 건너뛴다 */
    int sum = 0;
    for (int n = 1; n <= 10; n++) {
        if (n % 3 == 0)
            continue;               /* 아래를 건너뛰고 n++ 로 */
        sum += n;
    }
    printf("sum of 1..10 without multiples of 3: %d\n", sum);
    return 0;
}
