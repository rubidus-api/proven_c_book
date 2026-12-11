/* Reference answer: join ---
   concatenate two strings into newly allocated memory; check the size sum first. */
#include <stdckdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

[[nodiscard]]
char *join(const char *a, const char *b)
{
    size_t la = strlen(a);
    size_t lb = strlen(b);
    size_t size;
    /* + 1 is the room for the terminator */
    if (ckd_add(&size, la, lb) || ckd_add(&size, size, 1))
        return nullptr;
    char *s = malloc(size);
    if (s == nullptr)
        return nullptr;
    memcpy(s, a, la);
    /* move b together with its terminator */
    memcpy(s + la, b, lb + 1);
    return s;
}

int main(void)
{
    char *s = join("proven", "_c");
    char *t = join("", "");
    if (s == nullptr || t == nullptr) {
        free(s);
        free(t);
        return 1;
    }
    printf("[%s] (%zu) [%s] (%zu)\n", s, strlen(s), t, strlen(t));
    /* the receiver, not the lender, gives it back */
    free(s);
    free(t);
    return 0;
}
