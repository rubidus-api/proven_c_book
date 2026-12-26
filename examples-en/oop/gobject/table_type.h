// This part's way: one pointer to a table is the head of the object.
#pragma once
#include <stdlib.h>

typedef struct tshape tshape;
struct tshape_ops { long (*area)(const tshape *); };
struct tshape { const struct tshape_ops *ops; long w, h; };

[[gnu::noinline]] static long trect_area(const tshape *s) { return s->w * s->h; }
static const struct tshape_ops trect_ops = { .area = trect_area };

static tshape *tshape_new(long w, long h)
{
    tshape *s = malloc(sizeof *s);
    if (s) { s->ops = &trect_ops; s->w = w; s->h = h; }
    return s;
}
static void tshape_free(tshape *s) { free(s); }
