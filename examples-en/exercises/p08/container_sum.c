/* Reference answer: CONTAINER_OF --- recover the outer structure from a link
   embedded in it. The list code does not know the data's type; only the code
   that takes items out does. */
#include <stddef.h>
#include <stdio.h>

#define CONTAINER_OF(ptr, type, member) \
    ((type *)(void *)((char *)(ptr) - offsetof(type, member)))

struct link { struct link *next; };

struct task {
    int         id;
    const char *name;
    struct link node;                   /* need not be first */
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
