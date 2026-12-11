/* Reference answer: greeting ---
   the caller supplies the buffer; the return value reports truncation. */
#include <stdio.h>

int greeting(char *buf, size_t size, const char *name)
{
    /* characters it tried to write (terminator excluded) */
    return snprintf(buf, size, "hello, %s", name);
}

int main(void)
{
    char big[32];
    char small[8];

    int n = greeting(big, sizeof big, "Ada");
    printf("[%s] needed %d, %s\n", big, n,
           (size_t)n < sizeof big ? "fits" : "truncated");

    /* "hello, Ada" does not fit in 8 slots */
    n = greeting(small, sizeof small, "Ada");
    printf("[%s] needed %d, %s\n", small, n,
           (size_t)n < sizeof small ? "fits" : "truncated");
    return 0;
}
