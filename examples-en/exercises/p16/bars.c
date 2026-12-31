#include <stdio.h>

/* Reads a number from 0 to 20. Returns -1 when the input ends. */
int read_count(void)
{
    char line[100] = "";
    int n = 0;

    while (true) {
        printf("Pages? (0 to 20)\n");
        if (!fgets(line, sizeof line, stdin)) {
            return -1;
        }
        if (sscanf(line, "%d", &n) == 1 && n >= 0 && n <= 20) {
            return n;
        }
        printf("Please type a number from 0 to 20.\n");
    }
}

int main(void)
{
    int pages[7];
    int count = 0;

    while (count < 7) {
        int n = read_count();

        if (n == -1) {
            break;
        }
        pages[count] = n;
        count++;
    }

    for (int day = 0; day < count; day++) {
        printf("Day %d: ", day + 1);
        for (int i = 0; i < pages[day]; i++) {
            printf("*");
        }
        printf("\n");
    }
    return 0;
}
