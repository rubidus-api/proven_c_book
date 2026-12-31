#include <stdio.h>

enum state { CODE, SLASH, COMMENT, STAR, STRING, ESCAPE };

void strip(const char *text)
{
    enum state now = CODE;

    for (int i = 0; text[i] != '\0'; i++) {
        char c = text[i];

        switch (now) {
        case CODE:
            if (c == '/') {
                now = SLASH;              /* do not print it yet */
            } else {
                printf("%c", c);
                now = c == '"' ? STRING : CODE;
            }
            break;
        case SLASH:
            if (c == '*') {
                now = COMMENT;
            } else {
                printf("/");              /* it was only a slash */
                if (c != '/') {
                    printf("%c", c);
                    now = c == '"' ? STRING : CODE;
                }
            }
            break;
        case COMMENT:
            if (c == '*') {
                now = STAR;
            }
            break;
        case STAR:
            if (c == '/') {
                printf(" ");
                now = CODE;
            } else if (c != '*') {        /* "**" stays here */
                now = COMMENT;
            }
            break;
        case STRING:
            printf("%c", c);
            if (c == '\\') {
                now = ESCAPE;
            } else if (c == '"') {
                now = CODE;
            }
            break;
        case ESCAPE:
            printf("%c", c);
            now = STRING;
            break;
        }
    }
    if (now == SLASH) {
        printf("/");
    }
    printf("\n");
}

int main(void)
{
    strip("a = b /* why */ / c;");
    strip("x = 1; /***/ y = 2;");
    strip("s = \"/* kept */\";");
    strip("t = \"a\\\"/* kept */\"; /* gone */");
    strip("u = 8/*gone*/;");
    return 0;
}
