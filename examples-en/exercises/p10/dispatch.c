/* Reference answer: dispatch --- route commands through a table pairing command
   names with handler functions. Adding a command means adding a row to the
   table, not editing a switch. */
#include <stdio.h>
#include <string.h>

typedef int handler(int arg);           /* name the function type */

static int cmd_double(int x) { return 2 * x; }
static int cmd_negate(int x) { return -x; }
static int cmd_square(int x) { return x * x; }

static const struct {
    const char *name;
    handler *fn;
} commands[] = {
    { "double", cmd_double },
    { "negate", cmd_negate },
    { "square", cmd_square },
};

bool dispatch(const char *name, int arg, int *out)
{
    for (size_t i = 0; i < sizeof commands / sizeof commands[0]; i++)
        if (strcmp(commands[i].name, name) == 0) {
            *out = commands[i].fn(arg);   /* no need to write (*fn)(arg) */
            return true;
        }
    return false;
}

int main(void)
{
    const char *tests[] = { "double", "square", "cube" };
    for (size_t i = 0; i < 3; i++) {
        int r;
        if (dispatch(tests[i], 7, &r))
            printf("%s 7 = %d\n", tests[i], r);
        else
            printf("%s: unknown command\n", tests[i]);
    }
    return 0;
}
