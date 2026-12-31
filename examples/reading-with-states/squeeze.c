#include <stdio.h>

int main(void)
{
    const char *text = "one  two    three";
    bool inside = true;                   /* the last character was not a space */

    for (int i = 0; text[i] != '\0'; i++) {
        if (text[i] != ' ') {
            printf("%c", text[i]);
            inside = true;
        } else if (inside) {              /* the first space after a word */
            printf(" ");
            inside = false;
        }
    }
    printf("\n");
    return 0;
}
