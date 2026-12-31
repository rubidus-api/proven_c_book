#include <stdio.h>

enum { NAME_SIZE = 20, MAX_AMOUNT = 1000000 };
enum state { BEFORE, DIGITS, GAP, NAME };

/* Splits "3500 lunch" into an amount and a name.
   Returns false, and changes neither, when the line does not have that shape. */
bool split(const char *line, int *amount, char name[NAME_SIZE])
{
    enum state now = BEFORE;
    int value = 0;
    int length = 0;
    char word[NAME_SIZE] = "";

    for (int i = 0; line[i] != '\0' && line[i] != '\n'; i++) {
        char c = line[i];
        bool digit = c >= '0' && c <= '9';

        switch (now) {
        case BEFORE:
            if (digit) {
                value = c - '0';
                now = DIGITS;
            } else if (c != ' ') {
                return false;             /* "tea 3500" */
            }
            break;
        case DIGITS:
            if (c == ' ') {
                now = GAP;
            } else if (!digit) {
                return false;             /* "35x tea" */
            } else if (value > (MAX_AMOUNT - (c - '0')) / 10) {
                return false;             /* more than MAX_AMOUNT */
            } else {
                value = value * 10 + (c - '0');
            }
            break;
        case GAP:
            if (c != ' ') {
                word[0] = c;
                length = 1;
                now = NAME;
            }
            break;
        case NAME:
            if (length == NAME_SIZE - 1) {
                return false;             /* no room for the end mark */
            }
            word[length] = c;
            length++;
            break;
        }
    }
    if (now != NAME) {
        return false;                     /* "900": the line ended too early */
    }
    *amount = value;
    for (int i = 0; i <= length; i++) {
        name[i] = word[i];
    }
    return true;
}

int main(void)
{
    const char *const lines[] = {
        "3500 lunch", "  1200   bus", "8000 used book",
        "35x tea", "900", "", "99999999999 castle", "1000000 car", "1000001 car",
    };

    for (int i = 0; i < 9; i++) {
        int amount = 0;
        char name[NAME_SIZE] = "";

        if (split(lines[i], &amount, name)) {
            printf("[%s] -> %d and [%s]\n", lines[i], amount, name);
        } else {
            printf("[%s] -> no\n", lines[i]);
        }
    }
    return 0;
}
