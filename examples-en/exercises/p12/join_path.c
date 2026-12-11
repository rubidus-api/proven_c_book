/* Reference answer: join_path ---
   join dir and name with '/' into dst. Report failure if it was cut. */
#include <stdio.h>

[[nodiscard]]
bool join_path(char *dst, size_t cap, const char *dir, const char *name)
{
    int need = snprintf(dst, cap, "%s/%s", dir, name);
    /* negative is a format error, cap or more means "cut" --- a path not to use */
    return need >= 0 && (size_t)need < cap;
}

int main(void)
{
    char buf[16];
    const char *names[] = {"a.txt", "a-very-long-name.txt"};
    for (int i = 0; i < 2; i++) {
        if (join_path(buf, sizeof buf, "/tmp", names[i]))
            printf("ok:   %s\n", buf);
        else
            printf("cut:  %s (would have been longer)\n", buf);
    }
    return 0;
}
