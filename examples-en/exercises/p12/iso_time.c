/* Reference answer: iso_time --- write a time_t as UTC in the form
   "2026-12-11T09:30:00Z". If strftime returns 0 the buffer was too small,
   so report failure. */
#include <stdio.h>
#include <time.h>

bool iso_time(time_t t, char *buf, size_t cap)
{
    struct tm tm;
    /* the version without a static buffer */
    if (!gmtime_r(&t, &tm))
        return false;
    return strftime(buf, cap, "%Y-%m-%dT%H:%M:%SZ", &tm) != 0;
}

int main(void)
{
    char big[32], small[8];
    if (iso_time(0, big, sizeof big))
        printf("%s\n", big);
    bool ok = iso_time(0, small, sizeof small);
    printf("small buffer: %s\n", ok ? "ok" : "refused");
    return 0;
}
