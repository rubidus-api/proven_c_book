/* The public promise: only the three with the counter_ prefix. */
#ifndef COUNTER_H
#define COUNTER_H
#include <stddef.h>

typedef struct counter counter;
[[nodiscard]] counter *counter_new(size_t limit);
[[nodiscard]] bool     counter_hit(counter *c);
void                   counter_free(counter *c);

#endif
