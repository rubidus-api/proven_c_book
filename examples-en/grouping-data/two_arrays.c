#include <stdio.h>

int main(void)
{
    int amounts[3] = { 3500, 1200, 8000 };
    const char *names[3] = { "lunch", "bus", "book" };

    for (int start = 0; start < 2; start++) {
        int biggest = start;

        for (int i = start + 1; i < 3; i++) {
            if (amounts[i] > amounts[biggest]) {
                biggest = i;
            }
        }
        int kept = amounts[start];
        amounts[start] = amounts[biggest];
        amounts[biggest] = kept;
    }
    for (int i = 0; i < 3; i++) {
        printf("%6d  %s\n", amounts[i], names[i]);
    }
    return 0;
}
