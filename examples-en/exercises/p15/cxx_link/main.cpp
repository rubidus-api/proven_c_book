// The C++ caller.
#include <cstdio>
#include "mylib.h"

int main()
{
    std::printf("mylib_add(2, 3) = %d\n", mylib_add(2, 3));
    mylib_reset();
}
