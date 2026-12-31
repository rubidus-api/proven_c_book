#include <stdio.h>
#include <stdlib.h>

struct node {
    int value;
    struct node *next;
};

/* Keeps the list in order, smallest first. */
bool insert_sorted(struct node **link, int value)
{
    struct node *n = malloc(sizeof *n);

    if (n == nullptr) {
        return false;
    }
    while (*link != nullptr && (*link)->value < value) {
        link = &(*link)->next;
    }
    *n = (struct node){ .value = value, .next = *link };
    *link = n;
    return true;
}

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
    const int values[] = { 30, 10, 40, 20 };
    struct node *head = nullptr;
    bool ok = true;

    for (int i = 0; i < 4 && ok; i++) {
        ok = insert_sorted(&head, values[i]);
    }
    print(head);
    free_all(head);
    return ok ? 0 : 1;
}
