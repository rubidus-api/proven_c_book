/* Reference answer: two lines of areas ---
   read two lines in two stages and print how many values were parsed. */
#include <stdio.h>

int main(void)
{
    char line[100] = "";
    int w = 0;
    int h = 0;
    int got = 0;

    fgets(line, sizeof line, stdin);              /* first line */
    got = sscanf(line, "%d %d", &w, &h);
    printf("parsed %d value(s): w=%d h=%d area=%d\n", got, w, h, w * h);

    /* second line: empty the buffer too */
    line[0] = '\0';
    /* lay the floor again for every parse --- without this, */
    w = 0;
    /* a failed h keeps the first line's 4 */
    h = 0;
    fgets(line, sizeof line, stdin);
    got = sscanf(line, "%d %d", &w, &h);
    printf("parsed %d value(s): w=%d h=%d area=%d\n", got, w, h, w * h);
    return 0;
}
