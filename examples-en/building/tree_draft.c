#include <stdio.h>
#include <stdlib.h>

struct node {
    int value;
    struct node *left;
    struct node *right;
};

bool insert(struct node *n, int value)
{
    while (n != nullptr) {
        n = value < n->value ? n->left : n->right;
    }
    n = malloc(sizeof *n);
    if (n == nullptr) {
        return false;
    }
    *n = (struct node){ .value = value };
    return true;
}

int main(void)
{
    struct node *root = nullptr;

    printf("insert 50: %s\n", insert(root, 50) ? "done" : "failed");
    printf("insert 30: %s\n", insert(root, 30) ? "done" : "failed");
    printf("root is %s\n", root == nullptr ? "still empty" : "a node");
    return 0;
}
