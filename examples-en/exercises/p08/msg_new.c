/* Reference answer: msg_new --- allocate the header and the text as one block
   with a flexible array member. Count from offsetof; ask ckd_add about overflow. */
#include <stdckdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct msg {
    size_t len;
    char   text[];                      /* flexible array member */
};

static struct msg *msg_new(const char *s)
{
    size_t len = strlen(s);
    size_t size;
    /* header + text + null; refuse on overflow */
    if (ckd_add(&size, offsetof(struct msg, text), len)
        || ckd_add(&size, size, 1))
        return nullptr;
    struct msg *m = malloc(size);
    if (m == nullptr)
        return nullptr;
    m->len = len;
    memcpy(m->text, s, len + 1);
    return m;
}

int main(void)
{
    printf("sizeof %zu, offsetof %zu\n",
           sizeof(struct msg), offsetof(struct msg, text));
    struct msg *m = msg_new("hello");
    if (m == nullptr)
        return EXIT_FAILURE;
    printf("%zu \"%s\"\n", m->len, m->text);
    free(m);                            /* one malloc, one free */
    return 0;
}
