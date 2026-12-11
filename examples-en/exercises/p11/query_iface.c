/* Reference answer: a reduced COM. Every table starts with query and unref,
   and an object hands out other interfaces by number, raising the count when it
   does; at 0 the object is freed. */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

enum iid { IID_SHAPE = 1, IID_PRINT = 2 };
struct base_ops {                          /* head of every table */
    void *(*query)(void *self, enum iid id);
    void  (*unref)(void *self);
};
struct shape_if { struct base_ops b; double (*area)(void *self); };
struct print_if { struct base_ops b; void (*print)(void *self); };

/* One table pointer per interface; self is the address of that pointer. */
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
    if (out != nullptr) c->refs++;         /* count up when handing out */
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
    void *s = &c->shape;                   /* first hold: count 1 */
    const struct shape_if *si = *(const struct shape_if **)s;
    void *p = si->b.query(s, IID_PRINT);
    const struct print_if *pi = *(const struct print_if **)p;
    printf("area %.1f, refs %d\n", si->area(s), c->refs);
    pi->print(p);
    printf("unknown: %s\n", si->b.query(s, 99) ? "found" : "none");
    pi->b.unref(p);
    si->b.unref(s);                        /* last release */
    return 0;
}
