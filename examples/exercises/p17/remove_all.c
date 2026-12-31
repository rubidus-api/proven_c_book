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

/* Removes every node with this value. Returns how many there were. */
int remove_all(struct node **link, int value)
{
    int removed = 0;

    while (*link != nullptr) {
        if ((*link)->value == value) {
            struct node *gone = *link;

            *link = gone->next;           /* stay: the next one is here now */
            free(gone);
            removed++;
        } else {
            link = &(*link)->next;
        }
    }
    return removed;
}

int main(void)
{
    const int values[] = { 7, 3, 7, 7, 5, 7 };
    struct node *head = nullptr;
    bool ok = true;

    for (int i = 0; i < 6 && ok; i++) {
        ok = push_front(&head, values[i]);
    }
    if (ok) {
        printf("removed %d:", remove_all(&head, 7));
        for (struct node *n = head; n != nullptr; n = n->next) {
            printf(" %d", n->value);
        }
        printf("\nremoved %d\n", remove_all(&head, 9));
    }
    while (head != nullptr) {
        remove_all(&head, head->value);
    }
    return ok ? 0 : 1;
}
