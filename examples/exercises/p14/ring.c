/* 참고 답안: 크기가 정해진 고리 버퍼. 넣기와 꺼내기 모두 값을 복사하고, 가득
   차면 덮어쓰지 않고 거절한다. 칸 안을 가리키는 포인터는 밖으로 나가지 않는다. */
#include <stdio.h>

enum { CAP = 4 };
struct ring { int slot[CAP]; size_t head, count; };       /* head: 다음에 꺼낼 칸 */

[[nodiscard]] static bool ring_push(struct ring *r, const int *v)
{
    if (r->count == CAP) return false;                    /* 가득 참: 알린다 */
    r->slot[(r->head + r->count) % CAP] = *v;
    r->count++;
    return true;
}
[[nodiscard]] static bool ring_pop(struct ring *r, int *out)
{
    if (r->count == 0) return false;
    *out = r->slot[r->head];
    r->head = (r->head + 1) % CAP;
    r->count--;
    return true;
}

int main(void)
{
    struct ring r = { .head = 0, .count = 0 };
    for (int v = 1; v <= 5; v++)
        printf("push %d: %s\n", v, ring_push(&r, &v) ? "ok" : "full, refused");
    int out;
    for (int i = 0; i < 2; i++)
        if (ring_pop(&r, &out)) printf("pop -> %d\n", out);
    for (int v = 6; v <= 7; v++)
        printf("push %d: %s\n", v, ring_push(&r, &v) ? "ok" : "full, refused");
    while (ring_pop(&r, &out)) printf("pop -> %d\n", out);
    return 0;
}
