/* Reference answer: a pre-check that works without C23. Before adding, use the
   sign of b to look at the room left --- no signed overflow ever happens. Compare
   it with ckd_add on the boundary pairs. */
#include <stdckdint.h>
#include <stdint.h>
#include <stdio.h>

static bool add_ok(int64_t a, int64_t b)
{
    /* for b > 0, INT64_MAX - b cannot overflow */
    if (b > 0) return a <= INT64_MAX - b;
    /* for b <= 0, neither can INT64_MIN - b */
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
