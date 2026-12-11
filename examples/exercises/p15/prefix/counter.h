/* 공개 약속: 접두어 counter_ 가 붙은 셋뿐이다. */
#ifndef COUNTER_H
#define COUNTER_H
#include <stddef.h>

typedef struct counter counter;
[[nodiscard]] counter *counter_new(size_t limit);
[[nodiscard]] bool     counter_hit(counter *c);
void                   counter_free(counter *c);

#endif
