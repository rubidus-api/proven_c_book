/* The library itself --- built with the C compiler. */
#include "mylib.h"

static int calls;                     /* state used only inside */

int mylib_add(int a, int b) { calls++; return a + b; }
void mylib_reset(void) { calls = 0; }
