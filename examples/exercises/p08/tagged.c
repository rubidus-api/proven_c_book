/* 참고 답안: 태그된 공용체 --- 태그가 말하는 멤버만 읽고,
   읽기는 태그로 가르는 switch 한 곳으로 모은다. */
#include <stdio.h>

enum value_kind { V_INT, V_REAL, V_TEXT };

struct value {
    enum value_kind kind;
    union {                             /* 이름 없는 공용체(C11) */
        long        i;
        double      d;
        const char *s;
    };
};

static void print_value(const struct value *v)
{
    switch (v->kind) {
    case V_INT:  printf("int %ld\n", v->i);      break;
    case V_REAL: printf("real %g\n", v->d);      break;
    case V_TEXT: printf("text \"%s\"\n", v->s);  break;
    }
}

int main(void)
{
    const struct value vs[] = {
        { .kind = V_INT,  .i = 42 },
        { .kind = V_REAL, .d = 2.5 },
        { .kind = V_TEXT, .s = "hi" },
    };
    for (size_t i = 0; i < sizeof vs / sizeof vs[0]; i++)
        print_value(&vs[i]);
    printf("sizeof %zu\n", sizeof(struct value));
    return 0;
}
