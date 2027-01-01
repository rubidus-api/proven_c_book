/* 빌린 그릇을 늘리기 --- 결과를 다른 변수로 먼저 받는다 */
#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    size_t capacity = 2, count = 0;
    int *values = malloc(capacity * sizeof *values);
    if (!values) return 1;

    for (int n = 1; n <= 10; n++) {
        if (count == capacity) {
            size_t bigger = capacity * 2;
            int *moved = realloc(values, bigger * sizeof *moved);
            if (!moved) {           /* 실패해도 values 는 그대로 살아 있다 */
                free(values);
                return 1;
            }
            values = moved;         /* 성공했으니 이제 옛 주소는 쓰지 않는다 */
            capacity = bigger;
            printf("grew to %zu slots\n", capacity);
        }
        values[count++] = n * n;
    }

    printf("%zu values:", count);
    for (size_t i = 0; i < count; i++)
        printf(" %d", values[i]);
    putchar('\n');

    free(values);
    return 0;
}
