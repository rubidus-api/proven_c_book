/* 라이브러리 본체 --- C 컴파일러로 짓는다. */
#include "mylib.h"

static int calls;                     /* 안에서만 쓰는 상태 */

int mylib_add(int a, int b) { calls++; return a + b; }
void mylib_reset(void) { calls = 0; }
