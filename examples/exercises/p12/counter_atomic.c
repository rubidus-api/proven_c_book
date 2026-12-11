/* 참고 답안: counter_atomic ---
   같은 카운터를 잠금 대신 원자적 더하기로 올린다. */
#include <stdatomic.h>
#include <stdio.h>
#include <threads.h>

static atomic_long counter = 0;

static int work(void *arg)
{
    (void)arg;
    for (int i = 0; i < 1000000; i++)
        atomic_fetch_add(&counter, 1);      /* 읽고-더하고-쓰기가 쪼개지지 않는다 */
    return 0;
}

int main(void)
{
    thrd_t a, b;
    if (thrd_create(&a, work, nullptr) != thrd_success)
        return 1;
    if (thrd_create(&b, work, nullptr) != thrd_success) {
        thrd_join(a, nullptr);
        return 1;
    }
    thrd_join(a, nullptr);
    thrd_join(b, nullptr);
    printf("%ld\n", atomic_load(&counter));
    return 0;
}
