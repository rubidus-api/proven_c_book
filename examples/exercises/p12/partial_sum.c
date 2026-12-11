/* 참고 답안: partial_sum --- 갈래 넷이 배열을 넷으로 나눠 더한다.
   갈래마다 자기 부분합을 따로 두고, 주 갈래가 기다린 뒤 합친다 ---
   공유 변수를 두고 다투지 않으므로 잠금도 원자적 연산도 필요 없다. */
#include <stdio.h>
#include <threads.h>

enum { N = 1000000, T = 4 };
static int data[N];

struct job {
    const int *from;
    size_t count;
    long long sum;                          /* 이 갈래만 쓴다 */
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
    for (int t = 0; t < made; t++)          /* 만든 갈래만 기다린다 */
        thrd_join(th[t], nullptr);
    if (made != T) {
        fprintf(stderr, "only %d threads started\n", made);
        return 1;
    }
    long long total = 0;
    for (int t = 0; t < T; t++)             /* join 뒤라 읽어도 안전하다 */
        total += jobs[t].sum;
    printf("total = %lld\n", total);
    return 0;
}
