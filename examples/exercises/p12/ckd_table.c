/* 참고 답안: ckd_table ---
   rows × cols 개의 int 표를 할당한다. 크기 계산이 size_t 를 넘으면
   감긴 작은 수로 할당하지 않고 실패를 알린다. */
#include <stdckdint.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int *make_table(size_t rows, size_t cols)
{
    size_t cells, bytes;
    if (ckd_mul(&cells, rows, cols))                /* 칸 수가 넘친다 */
        return nullptr;
    if (ckd_mul(&bytes, cells, sizeof(int)))        /* 바이트 수가 넘친다 */
        return nullptr;
    return malloc(bytes);                           /* bytes 는 정확한 값이다 */
}

int main(void)
{
    int *a = make_table(1000, 1000);
    printf("1000 x 1000: %s\n", a ? "allocated" : "refused");
    free(a);

    /* 곱하면 2^64 를 넘는다 --- 그냥 곱했다면 감겨서 작은 블록이 나왔을 것이다 */
    int *b = make_table(SIZE_MAX / 2, 3);
    printf("huge:        %s\n", b ? "allocated" : "refused");
    free(b);
    return 0;
}
