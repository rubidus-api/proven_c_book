/* 참고 답안: msg_new --- 유연 배열 멤버로 머리와 글자를 한 덩어리로 잡는다.
   크기는 offsetof 에서부터 세고, 덧셈의 넘침은 ckd_add 로 묻는다. */
#include <stdckdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct msg {
    size_t len;
    char   text[];                      /* 유연 배열 멤버 */
};

static struct msg *msg_new(const char *s)
{
    size_t len = strlen(s);
    size_t size;
    /* 머리 + 글자 + 널. 넘치면 거절한다 */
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
    free(m);                            /* 한 번 잡고 한 번 놓는다 */
    return 0;
}
