#include "ledger.h"

#include <stdio.h>

int main(void)
{
    struct ledger l = { 0 };
    char line[100];

    while (fgets(line, sizeof line, stdin)) {
        if (!ledger_add_line(&l, line)) {
            printf("not recorded: %s", line);
        }
    }
    ledger_sort(&l);
    for (int i = 0; i < l.count; i++) {
        printf("%8d  %s\n", l.list[i].amount, l.list[i].name);
    }
    printf("%8d  total\n", ledger_total(&l));
    return 0;
}
