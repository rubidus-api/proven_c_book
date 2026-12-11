/* 참고 답안: C23 이전 컴파일러에서도 쓰는 사전 검사. 더하기 *전에* b 의 부호로
   남은 자리를 본다 --- 부호 있는 넘침을 한 번도 일으키지 않는다. ckd_add 와
   경계 쌍에서 결과가 같은지 견준다. */
#include <stdckdint.h>
#include <stdint.h>
#include <stdio.h>

static bool add_ok(int64_t a, int64_t b)
{
    /* b > 0 이면 INT64_MAX - b 는 넘치지 않는다 */
    if (b > 0) return a <= INT64_MAX - b;
    /* b <= 0 이면 INT64_MIN - b 도 넘치지 않는다 */
    return a >= INT64_MIN - b;
}

int main(void)
{
    const int64_t v[][2] = {
        { 10, -3 },        { INT64_MAX, 1 },  { INT64_MIN, -1 },
        { INT64_MAX, -1 }, { INT64_MIN, 0 },  { -1, INT64_MIN },
        { 0, INT64_MIN },  { INT64_MIN, INT64_MAX },
        { 5000000000000000000, 5000000000000000000 },
    };
    int agree = 0, n = (int)(sizeof v / sizeof v[0]);
    for (int i = 0; i < n; i++) {
        int64_t r;
        bool ok = add_ok(v[i][0], v[i][1]);
        bool ck = !ckd_add(&r, v[i][0], v[i][1]);
        printf("%20lld + %20lld : %s\n", (long long)v[i][0], (long long)v[i][1],
               ok ? "fits" : "overflow");
        agree += ok == ck;
    }
    printf("agrees with ckd_add: %d/%d\n", agree, n);
    return 0;
}
