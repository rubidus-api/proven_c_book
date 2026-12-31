#include <stdio.h>
#include <limits.h>

/* Reads a number from low to high. Returns low - 1 when the input ends. */
int read_number(int low, int high)
{
    char line[100] = "";
    int n = 0;

    while (fgets(line, sizeof line, stdin)) {
        if (sscanf(line, "%d", &n) == 1 && n >= low && n <= high) {
            return n;
        }
        printf("Please type a number from %d to %d.\n", low, high);
    }
    return low - 1;
}

int main(void)
{
    int count = 0;
    int total = 0;
    bool done = false;

    while (!done) {
        printf("1) add  2) total  3) quit\n");
        switch (read_number(1, 3)) {
        case 1: {
            printf("Amount?\n");
            int amount = read_number(1, 2000000000);
            if (amount < 1) {
                done = true;
            } else if (amount > INT_MAX - total) {
                printf("Too much to add up. Not recorded.\n");
            } else {
                total += amount;
                count++;
            }
            break;
        }
        case 2:
            printf("%d entries, total %d\n", count, total);
            break;
        default:                          /* 3, or the input ended */
            done = true;
            break;
        }
    }
    printf("Goodbye.\n");
    return 0;
}
