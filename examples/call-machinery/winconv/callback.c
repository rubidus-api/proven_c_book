// 콜백의 호출 규약. call 은 __stdcall 함수를 받기로 했다.
// good 은 약속을 지켰고, bad 는 CALLBACK 을 빠뜨렸다.
#include <windows.h>

typedef int (CALLBACK *callback)(int, int);

int call(callback f) { return f(1, 2); }

int CALLBACK good(int a, int b) { return a + b; }
int bad(int a, int b) { return a + b; }

#ifdef PASS_BAD
int pass_bad(void) { return call(bad); }   // 캐스트하지 않고 넘긴다
#endif
