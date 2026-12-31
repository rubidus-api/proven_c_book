#include <stdio.h>

int main(void)
{
    const char *const lines[] = { "3500 lunch", "1234567 lunch", "8000 used book" };

    for (int i = 0; i < 3; i++) {
        int amount = 0;
        char name[20] = "";

        if (sscanf(lines[i], "%6d %19s", &amount, name) == 2) {
            printf("[%s] -> %d and [%s]\n", lines[i], amount, name);
        }
    }
    return 0;
}
