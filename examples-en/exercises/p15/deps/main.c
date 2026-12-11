#include <stdio.h>
#include <string.h>
#include "greet.h"

int main(void)
{
    char buf[GREET_MAX];
    greet(buf);
    printf("%zu\n", strlen(buf));
    return 0;
}
