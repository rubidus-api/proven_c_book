#include <stdio.h>

int main(void)
{
    char line[100] = "";
    int total = 0;

    while (true) {
        int n = 0;

        printf("Number? (0 to stop)\n");
        if (!fgets(line, sizeof line, stdin)) {
            break;
        }
        sscanf(line, "%d", &n);
        /* here: leave the loop when n is 0 */
        total += n;
    }
    printf("Total: %d\n", total);
    return 0;
}
