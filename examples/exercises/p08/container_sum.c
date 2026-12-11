/* 참고 답안: CONTAINER_OF --- 자료 구조체 안에 박힌 고리에서
   바깥 구조체를 되찾는다. 목록 코드는 자료의 타입을 모르고, 꺼내는 쪽만 안다. */
#include <stddef.h>
#include <stdio.h>

#define CONTAINER_OF(ptr, type, member) \
    ((type *)(void *)((char *)(ptr) - offsetof(type, member)))

struct link { struct link *next; };

struct task {
    int         id;
    const char *name;
    struct link node;                   /* 맨 앞이 아니어도 된다 */
};

static int sum_ids(const struct link *head)
{
    int sum = 0;
    for (const struct link *l = head; l != nullptr; l = l->next) {
        const struct task *t = CONTAINER_OF(l, const struct task, node);
        sum += t->id;
    }
    return sum;
}

int main(void)
{
    struct task c = { .id = 30, .name = "c", .node = { nullptr } };
    struct task b = { .id = 20, .name = "b", .node = { &c.node } };
    struct task a = { .id = 10, .name = "a", .node = { &b.node } };
    printf("offset %zu, sum %d\n", offsetof(struct task, node), sum_ids(&a.node));
    return 0;
}
