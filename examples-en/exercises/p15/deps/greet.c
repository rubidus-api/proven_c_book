#include <string.h>
#include "greet.h"

void greet(char *out)                /* writes GREET_MAX - 1 characters and a NUL */
{
    memset(out, 'x', GREET_MAX - 1);
    out[GREET_MAX - 1] = '\0';
}
