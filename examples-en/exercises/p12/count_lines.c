/* Reference answer: count_lines ---
   count lines with getc, and tell whether the end came from
   "end of file" or "a read error". */
#include <stdio.h>

/* Returns the line count, or -1 on a read error.
   A last line without a newline still counts. */
long count_lines(FILE *f)
{
    long lines = 0;
    int c, last = '\n';                     /* an empty file has 0 lines */
    /* an int --- to tell EOF from 0xFF */
    while ((c = getc(f)) != EOF) {
        if (c == '\n')
            lines++;
        last = c;
    }
    if (ferror(f))                          /* ask why EOF came back */
        return -1;
    /* a last line ending without a newline */
    if (last != '\n')
        lines++;
    return lines;
}

int main(void)
{
    long n = count_lines(stdin);
    if (n < 0) {
        perror("count_lines");
        return 1;
    }
    printf("%ld\n", n);
    return 0;
}
