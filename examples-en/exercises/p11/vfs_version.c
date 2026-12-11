/* Reference answer: look at the version number first, and call the new slot only
   if this version has it and it is not empty; otherwise derive the value from the
   old slot (the SQLite VFS rule, rewritten for this book). */
#include <stdio.h>

struct vfs {
    int version;
    int (*current_time)(struct vfs *, double *);        /* v1: days */
    int (*current_time_ms)(struct vfs *, long long *);  /* v2: milliseconds */
};

static int days_v1(struct vfs *v, double *d)
{
    (void)v;
    *d = 2.5;
    return 0;
}
static int ms_v2(struct vfs *v, long long *ms)
{
    (void)v;
    *ms = 216000123;
    return 0;
}

static long long now_ms(struct vfs *v)
{
    long long ms;
    if (v->version >= 2 && v->current_time_ms && v->current_time_ms(v, &ms) == 0)
        return ms;
    double days = 0;
    v->current_time(v, &days);                          /* present since v1 */
    return (long long)(days * 86400000.0);
}

int main(void)
{
    struct vfs old = { .version = 1, .current_time = days_v1 };
    struct vfs neu = { .version = 2, .current_time = days_v1,
                       .current_time_ms = ms_v2 };
    /* v2 but slot empty */
    struct vfs half = { .version = 2, .current_time = days_v1 };
    printf("v1   %lld ms\n", now_ms(&old));
    printf("v2   %lld ms\n", now_ms(&neu));
    printf("v2/0 %lld ms\n", now_ms(&half));
    return 0;
}
