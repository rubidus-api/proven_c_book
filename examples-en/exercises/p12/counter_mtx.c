/* Reference answer: counter_mtx ---
   two threads increment the same counter. Guard it with an mtx_t and check
   the return values of creating and locking. */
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
        /* keep the work inside the lock short */
        counter += 1;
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
            break;                          /* wait only for the threads made */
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
