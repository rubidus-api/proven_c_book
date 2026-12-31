#include <stdio.h>

int main(void)
{
    int items[7] = { 9, 7, 8, 4, 1, 2, 3 };
    int count = 7;

    printf("largest: %d\n", items[0]);
    for (int i = 1; i < count; i++) {     /* close the gap by moving everything up */
        items[i - 1] = items[i];
    }
    count--;
    for (int i = 1; i < count; i++) {
        if (items[(i - 1) / 2] < items[i]) {
            printf("%d is above %d: promise broken\n", items[(i - 1) / 2], items[i]);
        }
    }
    return 0;
}
