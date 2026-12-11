/* Reference answer: append --- append strings to a fixed buffer. memccpy returns
   where it stopped at the null, so the end is never searched for again. If
   room runs out, truncate and return false. */
#include <stdio.h>
#include <string.h>

bool append(char *buf, size_t cap, size_t *len, const char *s)
{
    if (*len >= cap)
        return false;
    char *end = memccpy(buf + *len, s, '\0', cap - *len);
    if (!end) {                             /* the null did not fit */
        buf[cap - 1] = '\0';
        *len = cap - 1;
        return false;
    }
    *len = (size_t)(end - buf) - 1;         /* end is just past the null */
    return true;
}

int main(void)
{
    char buf[12] = "";
    size_t len = 0;
    bool a = append(buf, sizeof buf, &len, "abc");
    bool b = append(buf, sizeof buf, &len, "/def");
    bool c = append(buf, sizeof buf, &len, "/ghijk");
    printf("%d %d %d [%s] %zu\n", a, b, c, buf, len);
    return 0;
}
