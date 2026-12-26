// 재는 도구: 같은 일을 여러 번 하고 가장 짧은 한 번을 쓴다.
#pragma once
#include <time.h>

enum { ROUNDS = 40 };

static inline double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

// best 에 가장 짧은 시간을 남긴다
#define BEST_OF(best, ...) \
    do { \
        (best) = 1e9; \
        for (int r_ = 0; r_ < ROUNDS; r_++) { \
            double t0_ = now(); \
            __VA_ARGS__ \
            double dt_ = now() - t0_; \
            if (dt_ < (best)) (best) = dt_; \
        } \
    } while (0)
