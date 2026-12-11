/* Reference answer: sum_lines --- read one integer per line from standard input and
   add them. A line that is not a number is reported with its line number and
   skipped. Stop if the sum overflows. */
#include <errno.h>
#include <stdckdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    char line[128];
    long long sum = 0;
    unsigned lineno = 0;
    while (fgets(line, sizeof line, stdin)) {
        lineno++;
        line[strcspn(line, "\n")] = '\0';   /* strip the newline */
        char *end;
        errno = 0;
        long long v = strtoll(line, &end, 10);
        if (end == line || *end != '\0' || errno == ERANGE) {
            fprintf(stderr, "line %u: not a number: \"%s\"\n", lineno, line);
            continue;
        }
        if (ckd_add(&sum, sum, v)) {
            fprintf(stderr, "line %u: sum overflows\n", lineno);
            return 1;
        }
    }
    if (ferror(stdin))
        return 1;
    printf("sum = %lld\n", sum);
    return 0;
}
