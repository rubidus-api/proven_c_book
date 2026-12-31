#include "ledger.h"

#include <stdio.h>
#include <string.h>

/* Reads lines into l until an empty line or the end of the input. */
void read_ledger(struct ledger *l)
{
    char line[100];

    while (fgets(line, sizeof line, stdin) && strcmp(line, "\n") != 0) {
        if (!ledger_add_line(l, line)) {
            printf("not recorded: %s", line);
        }
    }
}

int main(void)
{
    struct ledger june = { 0 };
    struct ledger july = { 0 };

    read_ledger(&june);
    read_ledger(&july);

    int a = ledger_total(&june);
    int b = ledger_total(&july);
    printf("%d and %d: %s\n", a, b, a > b ? "the first" : a < b ? "the second" : "the same");
    return 0;
}
