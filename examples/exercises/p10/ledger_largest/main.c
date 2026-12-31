#include "ledger.h"

#include <stdio.h>

int main(void)
{
    struct ledger l = { 0 };
    struct entry top;

    printf("empty: %d\n", ledger_largest(&l, &top));
    ledger_add_line(&l, "3500 lunch");
    ledger_add_line(&l, "8000 book");
    if (ledger_largest(&l, &top)) {
        printf("%d %s\n", top.amount, top.name);
    }
    return 0;
}
