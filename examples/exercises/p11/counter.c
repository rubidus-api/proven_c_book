/* 참고 답안: 불투명 타입 하나 --- 헤더에는 이름과 함수만, 정의는 구현 파일에.
   예제는 한 파일이라 두 부분을 주석으로 가른다. */
#include <stdio.h>
#include <stdlib.h>

/* ---- counter.h: 쓰는 쪽이 보는 것 ---- */
typedef struct counter counter;               /* 불완전 타입 */
counter *counter_new(long start);             /* 실패하면 nullptr */
void     counter_free(counter *c);            /* nullptr 이면 아무것도 안 한다 */
void     counter_add(counter *c, long n);
long     counter_value(const counter *c);     /* 읽기만 한다 */

/* ---- counter.c: 라이브러리만 아는 것 ---- */
struct counter {
    long value;
    /* 바깥이 모르니 언제든 더할 수 있다 */
    long adds;
};

counter *counter_new(long start)
{
    counter *c = malloc(sizeof *c);
    if (c == nullptr)
        return nullptr;
    *c = (counter){ .value = start };
    return c;
}

void counter_free(counter *c) { free(c); }    /* free(nullptr) 도 무해하다 */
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
    counter_free(nullptr);                    /* 계약: 아무 일 없다 */
    return 0;
}
