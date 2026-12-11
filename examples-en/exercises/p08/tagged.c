/* Reference answer: a tagged union --- read only the member the tag names,
   and gather all reading in one switch on the tag. */
#include <stdio.h>

enum value_kind { V_INT, V_REAL, V_TEXT };

struct value {
    enum value_kind kind;
    union {                             /* anonymous union (C11) */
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
