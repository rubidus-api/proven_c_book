// The calling convention of a callback. call has agreed to take a __stdcall function.
// good keeps the promise; bad forgot CALLBACK.
#include <windows.h>

typedef int (CALLBACK *callback)(int, int);

int call(callback f) { return f(1, 2); }

int CALLBACK good(int a, int b) { return a + b; }
int bad(int a, int b) { return a + b; }

#ifdef PASS_BAD
int pass_bad(void) { return call(bad); }   // passed without a cast
#endif
