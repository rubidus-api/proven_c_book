#include <stdio.h>
#include <stdlib.h>

struct node {
    int value;
    struct node *left;
    struct node *right;
};

bool insert(struct node **link, int value)
{
    while (*link != nullptr) {
        if (value == (*link)->value) {
            return true;
        }
        link = value < (*link)->value ? &(*link)->left : &(*link)->right;
    }
    *link = malloc(sizeof **link);
    if (*link == nullptr) {
        return false;
    }
    **link = (struct node){ .value = value };
    return true;
}

// [excerpt tools]
bool contains(const struct node *n, int value)
{
    while (n != nullptr && n->value != value) {
        n = value < n->value ? n->left : n->right;
    }
    return n != nullptr;
}

int count(const struct node *n)
{
    return n == nullptr ? 0 : 1 + count(n->left) + count(n->right);
}
// [/excerpt]

// [excerpt remove]
bool remove_value(struct node **link, int value)
{
    while (*link != nullptr && (*link)->value != value) {
        link = value < (*link)->value ? &(*link)->left : &(*link)->right;
    }
    if (*link == nullptr) {
        return false;
    }

    struct node *gone = *link;

    if (gone->left != nullptr && gone->right != nullptr) {
        struct node **least = &gone->right;       /* the smallest on the right */

        while ((*least)->left != nullptr) {
            least = &(*least)->left;
        }
        gone->value = (*least)->value;            /* its value moves up */
        link = least;                             /* and that node goes instead */
        gone = *link;
    }
    *link = gone->left != nullptr ? gone->left : gone->right;
    free(gone);
    return true;
}
// [/excerpt]

void print(const struct node *n)
{
    if (n != nullptr) {
        print(n->left);
        printf("%d ", n->value);
        print(n->right);
    }
}

void free_tree(struct node *n)
{
    if (n != nullptr) {
        free_tree(n->left);
        free_tree(n->right);
        free(n);
    }
}

int main(void)
{
    const int values[] = { 50, 30, 70, 20, 40, 60, 80 };
    const int gone[] = { 20, 30, 50, 99 };        /* a leaf, one child, two children, none */
    struct node *root = nullptr;
    bool ok = true;

    for (int i = 0; i < 7 && ok; i++) {
        ok = insert(&root, values[i]);
    }
    if (ok) {
        printf("60? %d  65? %d  count %d\n", contains(root, 60), contains(root, 65), count(root));
        for (int i = 0; i < 4; i++) {
            bool found = remove_value(&root, gone[i]);

            printf("remove %d: %-4s", gone[i], found ? "yes" : "no");
            print(root);
            printf("\n");
        }
    }
    free_tree(root);
    return ok ? 0 : 1;
}
