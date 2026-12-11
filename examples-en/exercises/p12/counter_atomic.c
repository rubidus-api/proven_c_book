/* Reference answer: counter_atomic ---
   increment the same counter with an atomic add instead of a lock. */
#include <stdatomic.h>
#include <stdio.h>
#include <threads.h>

static atomic_long counter = 0;

static int work(void *arg)
{
    (void)arg;
    for (int i = 0; i < 1000000; i++)
        atomic_fetch_add(&counter, 1);      /* read-add-write is not split */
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
