#include <stdio.h>
#include <stdlib.h>

struct node {
    int value;
    struct node *next;
};

bool push_front(struct node **head, int value)
{
    struct node *n = malloc(sizeof *n);

    if (n == nullptr) {
        return false;
    }
    *n = (struct node){ .value = value, .next = *head };
    *head = n;
    return true;
}

// [excerpt remove]
/* Removes the first node with this value. */
bool remove_value(struct node **head, int value)
{
    struct node *before = nullptr;
    struct node *n = *head;

    while (n != nullptr && n->value != value) {
        before = n;
        n = n->next;
    }
    if (n == nullptr) {
        return false;
    }
    if (before == nullptr) {              /* it was the first node */
        *head = n->next;
    } else {
        before->next = n->next;
    }
    free(n);
    return true;
}
// [/excerpt]

void free_all(struct node *n)
{
    while (n != nullptr) {
        struct node *next = n->next;      /* read it before the node is gone */
        free(n);
        n = next;
    }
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
    struct node *head = nullptr;

    for (int i = 1; i <= 4; i++) {
        if (!push_front(&head, i * 10)) {
            free_all(head);
            return 1;
        }
    }
    print(head);
    remove_value(&head, 40);              /* the head */
    remove_value(&head, 20);              /* the middle */
    print(head);
    printf("remove 99: %s\n", remove_value(&head, 99) ? "yes" : "no");
    free_all(head);
    return 0;
}
