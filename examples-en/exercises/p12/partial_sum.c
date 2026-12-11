/* Reference answer: partial_sum --- four threads add up quarters of an array.
   Each thread keeps its own partial sum and the main thread combines them
   after waiting --- with no shared variable to fight over, neither a lock nor
   atomics is needed. */
#include <stdio.h>
#include <threads.h>

enum { N = 1000000, T = 4 };
static int data[N];

struct job {
    const int *from;
    size_t count;
    long long sum;                          /* written by this thread only */
};

static int work(void *arg)
{
    struct job *j = arg;
    long long s = 0;
    for (size_t i = 0; i < j->count; i++)
        s += j->from[i];
    j->sum = s;
    return 0;
}

int main(void)
{
    for (int i = 0; i < N; i++)
        data[i] = i % 10;
    struct job jobs[T];
    thrd_t th[T];
    int made = 0;
    for (int t = 0; t < T; t++) {
        size_t lo = (size_t)N * t / T, hi = (size_t)N * (t + 1) / T;
        jobs[t] = (struct job){ data + lo, hi - lo, 0 };
        if (thrd_create(&th[t], work, &jobs[t]) != thrd_success)
            break;
        made++;
    }
    for (int t = 0; t < made; t++)          /* wait only for the threads made */
        thrd_join(th[t], nullptr);
    if (made != T) {
        fprintf(stderr, "only %d threads started\n", made);
        return 1;
    }
    long long total = 0;
    for (int t = 0; t < T; t++)             /* safe to read after join */
        total += jobs[t].sum;
    printf("total = %lld\n", total);
    return 0;
}
