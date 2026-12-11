/* Reference answer: args --- with no arguments, print usage to standard error and
   return EXIT_FAILURE; otherwise print each one and return EXIT_SUCCESS. So
   the test can be repeated, run does the work and main tries both cases. */
#include <stdio.h>
#include <stdlib.h>

int run(int argc, char *argv[])
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s FILE...\n", argv[0]);
        return EXIT_FAILURE;
    }
    for (char **p = argv + 1; *p; p++)  /* argv[argc] is a null pointer */
        printf("arg: %s\n", *p);
    return EXIT_SUCCESS;
}

int main(void)
{
    char *none[] = { "prog", nullptr };
    char *two[] = { "prog", "a b", "c", nullptr };
    int r1 = run(1, none);
    int r2 = run(3, two);
    printf("statuses: %d %d\n", r1, r2);
    return 0;
}
