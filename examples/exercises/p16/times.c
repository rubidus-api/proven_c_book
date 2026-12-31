#include <stdio.h>

int main(void)
{
    char line[100] = "";
    int n = 0;

    printf("Which table?\n");
    fgets(line, sizeof line, stdin);
    if (sscanf(line, "%d", &n) != 1) {
        printf("That is not a number.\n");
        return 0;
    }
    for (int i = 1; i <= 9; i++) {
        printf("%d x %d = %d\n", n, i, n * i);
    }
    return 0;
}
