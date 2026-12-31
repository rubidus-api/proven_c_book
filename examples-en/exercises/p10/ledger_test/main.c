#include "ledger.h"

#include <stdio.h>

int main(void)
{
    const char *const good[] = { "3500 lunch", "  1 a", "1000000 car", "5 a b c" };
    const char *const bad[] = { "", "900", "35x tea", "tea 900", "1000001 car", "5 a name that is far too long" };
    int failed = 0;

    for (int i = 0; i < 4; i++) {
        struct ledger l = { 0 };
        if (!ledger_add_line(&l, good[i]) || l.count != 1) {
            printf("should be accepted: [%s]\n", good[i]);
            failed++;
        }
    }
    for (int i = 0; i < 6; i++) {
        struct ledger l = { 0 };
        if (ledger_add_line(&l, bad[i]) || l.count != 0) {
            printf("should be turned away: [%s]\n", bad[i]);
            failed++;
        }
    }

    struct ledger full = { 0 };
    for (int i = 0; i < LEDGER_MAX; i++) {
        if (!ledger_add_line(&full, "1 a")) {
            printf("no room at %d\n", i);
            failed++;
        }
    }
    if (ledger_add_line(&full, "1 a") || full.count != LEDGER_MAX) {
        printf("one too many\n");
        failed++;
    }

    if (failed == 0) {
        printf("all passed\n");
    }
    return failed != 0;
}
