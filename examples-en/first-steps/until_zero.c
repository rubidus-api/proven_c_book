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
        if (n == 0) {
            break;
        }
        total += n;
    }
    printf("Total: %d\n", total);
    return 0;
}
