#include <stdio.h>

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
    printf("got %d\n", read_number(1, 3));
    printf("got %d\n", read_number(1, 3));
    printf("got %d\n", read_number(1, 3));
    return 0;
}
