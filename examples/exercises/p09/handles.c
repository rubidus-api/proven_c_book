/* 참고 답안: handles --- 포인터 대신 (칸 번호, 세대) 핸들을 나눠 준다.
   칸을 풀 때 세대를 올리므로, 풀린 뒤의 낡은 핸들은 조회에서 걸러진다. */
#include <stdint.h>
#include <stdio.h>

enum { SLOTS = 4 };

struct handle { uint32_t slot, gen; };

static struct {
    uint32_t gen;
    bool used;
    int value;
} pool[SLOTS];

bool h_alloc(int value, struct handle *out)
{
    for (uint32_t i = 0; i < SLOTS; i++)
        if (!pool[i].used) {
            pool[i].used = true;
            pool[i].value = value;
            *out = (struct handle){ i, pool[i].gen };
            return true;
        }
    return false;
}

int *h_get(struct handle h)
{
    if (h.slot >= SLOTS || !pool[h.slot].used || pool[h.slot].gen != h.gen)
        return nullptr;                 /* 낡았거나 잘못된 핸들 */
    return &pool[h.slot].value;
}

void h_free(struct handle h)
{
    if (h_get(h)) {
        pool[h.slot].used = false;
        pool[h.slot].gen++;             /* 옛 핸들을 모두 무효로 */
    }
}

int main(void)
{
    struct handle a, b;
    if (!h_alloc(10, &a))
        return 1;
    h_free(a);
    if (!h_alloc(20, &b))               /* 같은 칸을 다시 쓴다 */
        return 1;
    int *pa = h_get(a), *pb = h_get(b);
    printf("same slot %d, old handle %s, new handle %d\n", a.slot == b.slot,
           pa ? "accepted" : "rejected", pb ? *pb : -1);
    return 0;
}
