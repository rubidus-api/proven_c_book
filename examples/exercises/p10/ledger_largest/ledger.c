#include "ledger.h"

#include <string.h>

enum state { BEFORE, DIGITS, GAP, NAME };

/* Splits "3500 lunch" into an amount and a name.
   Returns false, and leaves *out alone, when the line does not have that shape. */
static bool split(const char *line, struct entry *out)
{
    enum state now = BEFORE;
    struct entry read = { 0 };
    int length = 0;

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
            } else if (read.amount > (LEDGER_LARGEST - (c - '0')) / 10) {
                return false;             /* more than LEDGER_LARGEST */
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
            if (length == LEDGER_NAME - 1) {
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
static bool comes_first(struct entry a, struct entry b)
{
    if (a.amount != b.amount) {
        return a.amount > b.amount;
    }
    return strcmp(a.name, b.name) < 0;
}

bool ledger_add_line(struct ledger *l, const char *line)
{
    if (l->count == LEDGER_MAX || !split(line, &l->list[l->count])) {
        return false;
    }
    l->count++;
    return true;
}

void ledger_sort(struct ledger *l)
{
    for (int start = 0; start < l->count - 1; start++) {
        int first = start;

        for (int i = start + 1; i < l->count; i++) {
            if (comes_first(l->list[i], l->list[first])) {
                first = i;
            }
        }
        struct entry kept = l->list[start];
        l->list[start] = l->list[first];
        l->list[first] = kept;
    }
}

int ledger_total(const struct ledger *l)
{
    int total = 0;

    for (int i = 0; i < l->count; i++) {
        total += l->list[i].amount;
    }
    return total;
}

// [excerpt largest]
bool ledger_largest(const struct ledger *l, struct entry *out)
{
    if (l->count == 0) {
        return false;
    }
    int first = 0;

    for (int i = 1; i < l->count; i++) {
        if (comes_first(l->list[i], l->list[first])) {
            first = i;
        }
    }
    *out = l->list[first];
    return true;
}
// [/excerpt]
