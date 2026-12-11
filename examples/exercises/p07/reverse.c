/* 참고 답안: reverse --- 배열을 제자리에서 뒤집는다. */
#include <stdio.h>
#include <stddef.h>

void reverse(int *a, size_t n)
{
    /* n 이 0 이나 1 이면 한 번도 돌지 않는다 */
    for (size_t i = 0; i < n / 2; i++) {
        int t = a[i];
        a[i] = a[n - 1 - i];                /* n - 1 은 n > 0 일 때만 계산된다 */
        a[n - 1 - i] = t;
    }
}

static void show(const char *label, const int *a, size_t n)
{
    printf("%s:", label);
    for (size_t i = 0; i < n; i++)
        printf(" %d", a[i]);
    printf("\n");
}

int main(void)
{
    int one[1] = {7};
    int four[4] = {1, 2, 3, 4};
    int five[5] = {1, 2, 3, 4, 5};

    /* 원소 0개: 아무것도 건드리지 않아야 한다 */
    reverse(nullptr, 0);
    reverse(one, 1);
    reverse(four, 4);
    reverse(five, 5);                       /* 홀수: 가운데는 제자리 */
    show("empty", nullptr, 0);
    show("one", one, 1);
    show("four", four, 4);
    show("five", five, 5);
    return 0;
}
