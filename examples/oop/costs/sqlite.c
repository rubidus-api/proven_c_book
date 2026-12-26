// SQLite: 운영체제 표의 크기와, 판 번호를 확인하고 부르는 비용.
#include <stdio.h>
#include <sqlite3.h>
#include "timing.h"

enum { N = 1 << 14 };

int main(void)
{
    sqlite3_vfs *volatile slot = sqlite3_vfs_find(nullptr);
    if (!slot) return 1;
    printf("SQLite %s\n", sqlite3_libversion());
    printf("  table sqlite3_vfs           : %zu bytes, iVersion of the default VFS = %d\n",
           sizeof(sqlite3_vfs), slot->iVersion);
    printf("  table sqlite3_io_methods    : %zu bytes\n", sizeof(sqlite3_io_methods));
    if (slot->iVersion < 2 || !slot->xCurrentTimeInt64) return 1;
    sqlite3_int64 ms = 0;
    int bad = 0;
    double plain, gated;
    BEST_OF(plain,
        for (int i = 0; i < N; i++) { sqlite3_vfs *v = slot; bad |= v->xCurrentTimeInt64(v, &ms); }
    );
    BEST_OF(gated,
        for (int i = 0; i < N; i++) {
            sqlite3_vfs *v = slot;
            if (v->iVersion >= 2 && v->xCurrentTimeInt64) bad |= v->xCurrentTimeInt64(v, &ms);
        }
    );
    printf("  version check + ask the time: %.1fx the call without the check\n", gated / plain);
    return bad;
}
