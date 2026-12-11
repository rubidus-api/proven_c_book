/* Reference answer: read_line ---
   read a line of unknown length to its end, as a newly allocated string.
   The newline is dropped. nullptr at end of file with nothing read,
   or if allocation fails. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *read_line(FILE *f)
{
    size_t cap = 16, len = 0;
    char *buf = malloc(cap);
    if (buf == nullptr)
        return nullptr;
    int c;
    while ((c = getc(f)) != EOF && c != '\n') {
        if (len + 1 == cap) {               /* always keep one place for the NUL */
            char *tmp = realloc(buf, cap * 2);
            /* buf is still alive --- free it, do not lose it */
            if (tmp == nullptr) {
                free(buf);
                return nullptr;
            }
            buf = tmp;
            cap *= 2;
        }
        buf[len++] = (char)c;
    }
    if (c == EOF && len == 0) {             /* ended with nothing read */
        free(buf);
        return nullptr;
    }
    buf[len] = '\0';
    return buf;
}

int main(void)
{
    char *line;
    while ((line = read_line(stdin)) != nullptr) {
        printf("%zu: %s\n", strlen(line), line);
        free(line);
    }
    return 0;
}
