/* 참고 답안: counter_mtx ---
   두 갈래가 같은 카운터를 올린다. mtx_t 로 지키고, 만들기와 잠그기의
   반환값을 모두 확인한다. */
#include <stdio.h>
#include <threads.h>

static long counter = 0;
static mtx_t lock;

static int work(void *arg)
{
    (void)arg;
    for (int i = 0; i < 1000000; i++) {
        if (mtx_lock(&lock) != thrd_success)
            return 1;
        counter += 1;                       /* 잠금 안의 일은 짧게 */
        mtx_unlock(&lock);
    }
    return 0;
}

int main(void)
{
    if (mtx_init(&lock, mtx_plain) != thrd_success) {
        fputs("mtx_init failed\n", stderr);
        return 1;
    }
    thrd_t t[2];
    int made = 0;
    for (; made < 2; made++)
        if (thrd_create(&t[made], work, nullptr) != thrd_success)
            break;                          /* 만든 것만 기다린다 */
    int failed = made < 2;
    for (int i = 0; i < made; i++) {
        int r;
        thrd_join(t[i], &r);
        failed |= r != 0;
    }
    mtx_destroy(&lock);
    if (failed) {
        fputs("a thread failed\n", stderr);
        return 1;
    }
    printf("%ld\n", counter);
    return 0;
}
