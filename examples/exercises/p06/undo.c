#include <limits.h>
#include <stdio.h>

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
    int amounts[100];
    int count = 0;
    int total = 0;
    bool done = false;

    while (!done) {
        printf("1) add  2) total  3) undo  4) quit\n");
        switch (read_number(1, 4)) {
        case 1: {
            printf("Amount?\n");
            int amount = read_number(1, 1000000);
            if (amount < 1) {
                done = true;
            } else if (count == 100 || amount > INT_MAX - total) {
                printf("No room. Not recorded.\n");
            } else {
                amounts[count] = amount;
                count++;
                total += amount;
            }
            break;
        }
        case 2:
            printf("%d entries, total %d\n", count, total);
            break;
        case 3:
            if (count == 0) {
                printf("Nothing to undo.\n");
            } else {
                count--;
                total -= amounts[count];
                printf("Removed %d.\n", amounts[count]);
            }
            break;
        default:
            done = true;
            break;
        }
    }
    printf("Goodbye.\n");
    return 0;
}
