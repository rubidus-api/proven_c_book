/* Reference answer: one opaque type --- the header has only the name and the
   functions, the definition lives in the implementation file. This example is a
   single file, so comments mark the two parts. */
#include <stdio.h>
#include <stdlib.h>

/* ---- counter.h: what users see ---- */
typedef struct counter counter;               /* incomplete type */
counter *counter_new(long start);             /* nullptr on failure */
void     counter_free(counter *c);            /* does nothing for nullptr */
void     counter_add(counter *c, long n);
long     counter_value(const counter *c);     /* read only */

/* ---- counter.c: known only to the library ---- */
struct counter {
    long value;
    long adds;                                /* unseen outside, so free to add */
};

counter *counter_new(long start)
{
    counter *c = malloc(sizeof *c);
    if (c == nullptr)
        return nullptr;
    *c = (counter){ .value = start };
    return c;
}

void counter_free(counter *c) { free(c); }    /* free(nullptr) is harmless too */
void counter_add(counter *c, long n) { c->value += n; c->adds++; }
long counter_value(const counter *c) { return c->value; }

/* ---- main.c ---- */
int main(void)
{
    counter *c = counter_new(10);
    if (c == nullptr)
        return 1;
    counter_add(c, 5);
    counter_add(c, -2);
    printf("value %ld\n", counter_value(c));
    counter_free(c);
    counter_free(nullptr);                    /* contract: nothing happens */
    return 0;
}
