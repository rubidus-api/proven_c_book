/* 참고 답안: elapsed ---
   걸린 시간을 잰다. 뒤로 가지 않는 단조 시계(C23 TIME_MONOTONIC)를 쓰되,
   라이브러리가 아직 그 이름을 모르면 벽시계로 물러서고 그 사실을 알린다. */
#include <stdio.h>
#include <time.h>

#ifdef TIME_MONOTONIC
#define CLOCK_BASE TIME_MONOTONIC
#define BASE_NAME "monotonic"
#else
#define CLOCK_BASE TIME_UTC                  /* 시각 동기화로 뒤로 갈 수 있다 */
#define BASE_NAME "utc (no TIME_MONOTONIC here)"
#endif

static double seconds_between(struct timespec a, struct timespec b)
{
    return (double)(b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) / 1e9;
}

int main(void)
{
    struct timespec t0, t1;
    if (timespec_get(&t0, CLOCK_BASE) == 0) {  /* 0 이면 그 기준을 모른다 */
        fputs("clock base not supported\n", stderr);
        return 1;
    }
    volatile double sink = 0;
    for (long i = 0; i < 50000000; i++)        /* 잴 일 */
        sink += (double)i;
    if (timespec_get(&t1, CLOCK_BASE) == 0)
        return 1;
    double s = seconds_between(t0, t1);
    printf("base: %s\n", BASE_NAME);
    printf("elapsed is %s\n", s >= 0 ? "non-negative" : "NEGATIVE");
    return 0;
}
