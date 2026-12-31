#include <stdio.h>
#include <stdlib.h>

struct node {
    int value;
    struct node *next;
};

int allowed = 2;                          /* how many more times borrow() succeeds */

void *borrow(size_t size)
{
    if (allowed == 0) {
        return nullptr;
    }
    allowed--;
    return malloc(size);
}

bool push_front(struct node **head, int value)
{
    struct node *n = borrow(sizeof *n);

    if (n == nullptr) {
        return false;
    }
    *n = (struct node){ .value = value, .next = *head };
    *head = n;
    return true;
}

int main(void)
{
    struct node *head = nullptr;
    int borrowed = 0;
    int freed = 0;

    for (int i = 1; i <= 4; i++) {
        if (push_front(&head, i * 10)) {
            borrowed++;
        } else {
            printf("no memory for %d\n", i * 10);
        }
    }
    while (head != nullptr) {
        struct node *next = head->next;
        printf("%d ", head->value);
        free(head);
        freed++;
        head = next;
    }
    printf("\nborrowed %d, gave back %d\n", borrowed, freed);
    return 0;
}
