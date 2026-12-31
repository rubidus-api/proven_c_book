#include <stdio.h>
#include <string.h>

int main(void)
{
    char line[16];                        /* small, so that it is easy to test */
    bool skipping = false;                /* throwing away the rest of a long line */

    while (fgets(line, sizeof line, stdin)) {
        size_t length = strlen(line);
        bool ended = length > 0 && line[length - 1] == '\n';

        if (!skipping && !ended && !feof(stdin)) {
            printf("line too long: %s...\n", line);
            skipping = true;
        } else if (!skipping) {
            line[strcspn(line, "\n")] = '\0';
            printf("read [%s]\n", line);
        }
        if (ended) {
            skipping = false;
        }
    }
    return 0;
}
