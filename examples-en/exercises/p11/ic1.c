/* Reference answer: a one-entry inline cache for one call site. A static
   variable beside the site remembers "last class -> method found", and the slow
   lookup is skipped when the class is the same. */
#include <stdio.h>
#include <string.h>

typedef double (*method)(double);
struct entry { const char *name; method fn; };
struct class { const char *name; const struct entry *methods; size_t n; };
struct obj   { const struct class *cls; double a; };

static double circle_area(double a) { return 3.0 * a * a; }
static double square_area(double a) { return a * a; }
static const struct entry circle_m[] = { { "area", circle_area } };
static const struct entry square_m[] = { { "area", square_area } };
static const struct class circle = { "Circle", circle_m, 1 };
static const struct class square = { "Square", square_m, 1 };

static int slow_lookups;
static method lookup(const struct class *c, const char *name)   /* slow lookup */
{
    slow_lookups++;
    for (size_t i = 0; i < c->n; i++)
        if (strcmp(c->methods[i].name, name) == 0)
            return c->methods[i].fn;
    return nullptr;
}

static double area(const struct obj *o)
{
    static const struct class *last_cls;         /* this site's cache */
    static method              last_fn;
    if (o->cls != last_cls) {                    /* miss: look up, remember */
        last_fn  = lookup(o->cls, "area");
        last_cls = o->cls;
    }
    return last_fn(o->a);                        /* hit: one comparison */
}

int main(void)
{
    struct obj same[6], mixed[6];
    for (int i = 0; i < 6; i++) {
        same[i]  = (struct obj){ &circle, 1.0 };
        mixed[i] = (struct obj){ i % 2 ? &square : &circle, 1.0 };
    }
    double s = 0;
    for (int i = 0; i < 6; i++) s += area(&same[i]);
    printf("one class : sum %.0f, slow lookups %d\n", s, slow_lookups);
    slow_lookups = 0; s = 0;
    for (int i = 0; i < 6; i++) s += area(&mixed[i]);
    printf("alternate : sum %.0f, slow lookups %d\n", s, slow_lookups);
    return 0;
}
