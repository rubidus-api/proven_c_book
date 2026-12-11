/* Reference answer: a function that reads the clock itself changes the test's
   fixture on every run. Take "now" as an argument, and the test passes a fixed
   time while only the real program reads the clock. */
#include <stdio.h>
#include <string.h>
#include <time.h>

/* Days left, as text. now comes from outside */
static const char *due_label(time_t due, time_t now)
{
    double left = difftime(due, now);
    if (left < 0) return "overdue";
    if (left < 86400) return "due today";
    return "later";
}

struct fixture { const char *why; time_t due, now; const char *want; };

int main(void)
{
    const time_t t0 = 1'700'000'000;                    /* a fixed time: the fixture */
    const struct fixture F[] = {
        { "an hour late",   t0 - 3600,      t0, "overdue" },
        { "an hour left",   t0 + 3600,      t0, "due today" },
        { "★ exactly one day left --- the boundary", t0 + 86400, t0, "later" },
        { "two days left",     t0 + 2 * 86400, t0, "later" },
    };
    int failed = 0;
    for (size_t i = 0; i < sizeof F / sizeof F[0]; i++) {
        const char *got = due_label(F[i].due, F[i].now);
        bool ok = strcmp(got, F[i].want) == 0;
        printf("  %s %s: %s\n", ok ? "ok  " : "FAIL", F[i].why, got);
        failed += !ok;
    }
    printf("real program, against now: %s\n", due_label(time(nullptr) + 7 * 86400, time(nullptr)));
    return failed;
}
