#include <stdio.h>
#include <stdlib.h>

struct node {
    int value;
    struct node *left;
    struct node *right;
};

// [excerpt insert]
bool insert(struct node **link, int value)
{
    while (*link != nullptr) {
        if (value == (*link)->value) {
            return true;                  /* already here */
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
// [/excerpt]

// [excerpt walk]
void in_order(const struct node *n)
{
    if (n != nullptr) {
        in_order(n->left);
        printf("%d ", n->value);
        in_order(n->right);
    }
}

void outline(const struct node *n, int depth)
{
    if (n != nullptr) {
        printf("%*s%d\n", depth * 2, "", n->value);
        outline(n->left, depth + 1);
        outline(n->right, depth + 1);
    }
}
// [/excerpt]

// [excerpt height]
int height(const struct node *n)
{
    if (n == nullptr) {
        return 0;
    }
    int l = height(n->left);
    int r = height(n->right);

    return 1 + (l > r ? l : r);
}
// [/excerpt]

// [excerpt free]
void free_tree(struct node *n)
{
    if (n != nullptr) {
        free_tree(n->left);
        free_tree(n->right);
        free(n);                          /* children first */
    }
}
// [/excerpt]

// [excerpt main]
int main(void)
{
    const int mixed[] = { 50, 30, 70, 20, 40, 60, 80 };
    struct node *a = nullptr;
    struct node *b = nullptr;
    bool ok = true;

    for (int i = 0; i < 7; i++) {
        ok = insert(&a, mixed[i]) && ok;
        ok = insert(&b, (i + 2) * 10) && ok;     /* already in order */
    }
    if (ok) {
        in_order(a);
        printf("\n");
        outline(a, 0);
        printf("height, mixed input: %d\nheight, sorted input: %d\n", height(a), height(b));
    }
    free_tree(a);
    free_tree(b);
    return ok ? 0 : 1;
}
// [/excerpt]
