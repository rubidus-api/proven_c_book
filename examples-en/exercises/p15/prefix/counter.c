/* The workings: helpers and state are kept inside the file with static. */
#include <stdlib.h>
#include "counter.h"

struct counter { size_t n, limit; };

static size_t live;                                  /* how many exist --- invisible outside */

static bool at_limit(const counter *c) { return c->n >= c->limit; }

counter *counter_new(size_t limit)
{
    counter *c = malloc(sizeof *c);
    if (c) { *c = (counter){ .limit = limit }; live++; }
    return c;
}

bool counter_hit(counter *c)
{
    if (at_limit(c)) return false;
    c->n++;
    return true;
}

void counter_free(counter *c)
{
    if (c) { live--; free(c); }
}
