/* 참고 답안: 판 번호를 먼저 보고, 그 칸이 있는 판이고 비어 있지 않을 때만 새
   칸을 부른다. 아니면 옛 칸으로 같은 값을 만든다(SQLite 의 VFS 규칙을 이 책이
   다시 쓴 것). */
#include <stdio.h>

struct vfs {
    int version;
    int (*current_time)(struct vfs *, double *);        /* 판 1: 날 수 */
    int (*current_time_ms)(struct vfs *, long long *);  /* 판 2: 밀리초 */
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
    v->current_time(v, &days);                          /* 판 1 에도 있는 칸 */
    return (long long)(days * 86400000.0);
}

int main(void)
{
    struct vfs old = { .version = 1, .current_time = days_v1 };
    struct vfs neu = { .version = 2, .current_time = days_v1,
                       .current_time_ms = ms_v2 };
    /* 판 2 인데 칸이 비었다 */
    struct vfs half = { .version = 2, .current_time = days_v1 };
    printf("v1   %lld ms\n", now_ms(&old));
    printf("v2   %lld ms\n", now_ms(&neu));
    printf("v2/0 %lld ms\n", now_ms(&half));
    return 0;
}
