/* Reference answer: refuse rather than truncate. Look at the "length that would
   have been needed" snprintf returns, and report failure when it is at least the
   buffer size. [[nodiscard]] keeps callers from throwing the result away. */
#include <stdio.h>

[[nodiscard]]
static bool build_path(char *out, size_t cap, const char *dir, const char *name)
{
    int n = snprintf(out, cap, "%s/%s", dir, name);
    if (n < 0 || (size_t)n >= cap) {               /* encoding error, or truncated */
        if (cap > 0) out[0] = '\0';                /* leave no half-written path */
        return false;
    }
    return true;
}

int main(void)
{
    char path[24];
    const char *names[] = { "notes.txt", "a-rather-long-report-name.txt" };
    for (int i = 0; i < 2; i++) {
        if (build_path(path, sizeof path, "/srv/app", names[i]))
            printf("open \"%s\"\n", path);
        else
            printf("refused: \"%s\" does not fit in %zu bytes\n",
                   names[i], sizeof path);
    }
    return 0;
}
