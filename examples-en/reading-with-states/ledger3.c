#include <stdio.h>
#include <string.h>

enum { NAME_SIZE = 20, MAX_ENTRIES = 100, MAX_AMOUNT = 1000000 };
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

// [excerpt main]
int main(void)
{
    char line[100];
    int amounts[MAX_ENTRIES];
    char names[MAX_ENTRIES][NAME_SIZE];
    int count = 0;

    while (count < MAX_ENTRIES && fgets(line, sizeof line, stdin)) {
        if (split(line, &amounts[count], names[count])) {
            count++;
        } else {
            line[strcspn(line, "\n")] = '\0';    /* the last line may have no newline */
            printf("cannot read: %s\n", line);
        }
    }
    for (int i = 0; i < count; i++) {
        printf("%8d  %s\n", amounts[i], names[i]);
    }
    return 0;
}
// [/excerpt]
