/* 참고 답안: COM 을 줄인 모양. 모든 표의 첫 칸들은 query · unref 이고,
   객체는 번호로 다른 인터페이스를 내준다. 내줄 때 계수를 올리고, 0 이 되면
   해제한다. */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

enum iid { IID_SHAPE = 1, IID_PRINT = 2 };
struct base_ops {                          /* 모든 표의 머리 */
    void *(*query)(void *self, enum iid id);
    void  (*unref)(void *self);
};
struct shape_if { struct base_ops b; double (*area)(void *self); };
struct print_if { struct base_ops b; void (*print)(void *self); };

/* 인터페이스마다 표 포인터 하나. self 는 그 표 포인터의 주소다. */
struct circle {
    const struct shape_if *shape;
    const struct print_if *print;
    int    refs;
    double r;
};
#define OF(p, m) ((struct circle *)((char *)(p) - offsetof(struct circle, m)))

static void *query(struct circle *c, enum iid id)
{
    void *out = nullptr;
    if (id == IID_SHAPE) out = &c->shape;
    if (id == IID_PRINT) out = &c->print;
    if (out != nullptr) c->refs++;         /* 내줄 때 계수를 올린다 */
    return out;
}
static void unref(struct circle *c)
{
    if (--c->refs == 0) {
        printf("freed\n");
        free(c);
    }
}

static void  *s_query(void *s, enum iid id) { return query(OF(s, shape), id); }
static void   s_unref(void *s)              { unref(OF(s, shape)); }
static double s_area(void *s)  { return 3.0 * OF(s, shape)->r * OF(s, shape)->r; }
static void  *p_query(void *p, enum iid id) { return query(OF(p, print), id); }
static void   p_unref(void *p)              { unref(OF(p, print)); }
static void   p_print(void *p) { printf("circle r=%.1f\n", OF(p, print)->r); }

static const struct shape_if shape_tbl = { { s_query, s_unref }, s_area };
static const struct print_if print_tbl = { { p_query, p_unref }, p_print };

int main(void)
{
    struct circle *c = malloc(sizeof *c);
    if (c == nullptr)
        return 1;
    *c = (struct circle){ &shape_tbl, &print_tbl, 1, 2.0 };
    void *s = &c->shape;                   /* 처음 쥔 것: 계수 1 */
    const struct shape_if *si = *(const struct shape_if **)s;
    void *p = si->b.query(s, IID_PRINT);
    const struct print_if *pi = *(const struct print_if **)p;
    printf("area %.1f, refs %d\n", si->area(s), c->refs);
    pi->print(p);
    printf("unknown: %s\n", si->b.query(s, 99) ? "found" : "none");
    pi->b.unref(p);
    si->b.unref(s);                        /* 마지막 놓기 */
    return 0;
}
