#include <string.h>
#include "greet.h"

void greet(char *out)                /* GREET_MAX - 1 글자와 NUL 을 쓴다 */
{
    memset(out, 'x', GREET_MAX - 1);
    out[GREET_MAX - 1] = '\0';
}
