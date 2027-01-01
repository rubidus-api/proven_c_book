#include <stdio.h>
#include <string.h>

enum { NAME_SIZE = 20, MAX_ENTRIES = 100, MAX_AMOUNT = 1000000 };
enum state { BEFORE, DIGITS, GAP, NAME };

struct entry {
    int amount;
    char name[NAME_SIZE];
};

// [excerpt split]
/* Splits "3500 lunch" into an amount and a name.
   Returns false, and leaves *out alone, when the line does not have that shape. */
bool split(const char *line, struct entry *out)
{
    enum state now = BEFORE;
    struct entry read = { 0 };
    int length = 0;
    // [/excerpt]

    for (int i = 0; line[i] != '\0' && line[i] != '\n'; i++) {
        char c = line[i];
        bool digit = c >= '0' && c <= '9';

        switch (now) {
        case BEFORE:
            if (digit) {
                read.amount = c - '0';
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
            } else if (read.amount > (MAX_AMOUNT - (c - '0')) / 10) {
                return false;             /* more than MAX_AMOUNT */
            } else {
                read.amount = read.amount * 10 + (c - '0');
            }
            break;
        case GAP:
            if (c != ' ') {
                read.name[0] = c;
                length = 1;
                now = NAME;
            }
            break;
        case NAME:
            if (length == NAME_SIZE - 1) {
                return false;             /* no room for the end mark */
            }
            read.name[length] = c;
            length++;
            break;
        }
    }
    if (now != NAME) {
        return false;                     /* "900": the line ended too early */
    }
    *out = read;
    return true;
}

/* The larger amount comes first; between equal amounts, the name decides. */
bool comes_first(struct entry a, struct entry b)
{
    if (a.amount != b.amount) {
        return a.amount > b.amount;
    }
    return strcmp(a.name, b.name) < 0;
}

void sort_entries(struct entry list[], int count)
{
    for (int start = 0; start < count - 1; start++) {
        int first = start;

        for (int i = start + 1; i < count; i++) {
            if (comes_first(list[i], list[first])) {
                first = i;
            }
        }
        struct entry kept = list[start];
        list[start] = list[first];
        list[first] = kept;
    }
}

// [excerpt main]
int main(void)
{
    char line[100];
    struct entry list[MAX_ENTRIES];
    int count = 0;
    int total = 0;                        /* 100 entries of a million at most: it fits */

    while (count < MAX_ENTRIES && fgets(line, sizeof line, stdin)) {
        if (split(line, &list[count])) {
            total += list[count].amount;
            count++;
        } else {
            line[strcspn(line, "\n")] = '\0';    /* the last line may have no newline */
            printf("cannot read: %s\n", line);
        }
    }
    sort_entries(list, count);
    for (int i = 0; i < count; i++) {
        printf("%8d  %s\n", list[i].amount, list[i].name);
    }
    printf("%8d  total\n", total);
    return 0;
}
// [/excerpt]
