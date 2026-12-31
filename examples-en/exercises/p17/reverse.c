#include <stdio.h>
#include <stdlib.h>

struct node {
    int value;
    struct node *next;
};

struct node *reverse(struct node *n)
{
    struct node *done = nullptr;

    while (n != nullptr) {
        struct node *next = n->next;      /* hold on to the rest */

        n->next = done;
        done = n;
        n = next;
    }
    return done;
}

void print(const struct node *n)
{
    for (; n != nullptr; n = n->next) {
        printf("%d -> ", n->value);
    }
    printf("end\n");
}

int main(void)
{
    struct node c = { 3, nullptr };
    struct node b = { 2, &c };
    struct node a = { 1, &b };

    print(&a);
    struct node *head = reverse(&a);
    print(head);
    print(reverse(nullptr));
    return 0;
}
