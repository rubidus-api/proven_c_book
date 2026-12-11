/* 사정: 도우미와 상태는 static 으로 파일 안에 가둔다. */
#include <stdlib.h>
#include "counter.h"

struct counter { size_t n, limit; };

static size_t live;                                  /* 만든 수 --- 밖에서 못 본다 */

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
