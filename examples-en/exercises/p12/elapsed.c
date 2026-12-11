/* Reference answer: elapsed ---
   measure elapsed time with the monotonic clock (C23 TIME_MONOTONIC),
   which never goes back. If the library does not know the name yet,
   fall back to the wall clock and say so. */
#include <stdio.h>
#include <time.h>

#ifdef TIME_MONOTONIC
#define CLOCK_BASE TIME_MONOTONIC
#define BASE_NAME "monotonic"
#else
#define CLOCK_BASE TIME_UTC                  /* can go back on time sync */
#define BASE_NAME "utc (no TIME_MONOTONIC here)"
#endif

static double seconds_between(struct timespec a, struct timespec b)
{
    return (double)(b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) / 1e9;
}

int main(void)
{
    struct timespec t0, t1;
    if (timespec_get(&t0, CLOCK_BASE) == 0) {  /* 0 means the base is unknown */
        fputs("clock base not supported\n", stderr);
        return 1;
    }
    volatile double sink = 0;
    for (long i = 0; i < 50000000; i++)        /* the work to time */
        sink += (double)i;
    if (timespec_get(&t1, CLOCK_BASE) == 0)
        return 1;
    double s = seconds_between(t0, t1);
    printf("base: %s\n", BASE_NAME);
    printf("elapsed is %s\n", s >= 0 ? "non-negative" : "NEGATIVE");
    return 0;
}
