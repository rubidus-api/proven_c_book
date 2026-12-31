#include <stdio.h>

int main(void)
{
    char line[100] = "";
    int n = 0;

    printf("From?\n");
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "%d", &n) != 1) {
        printf("Not a number.\n");
        return 0;
    }
    for (int i = n; i > 0; i--) {
        printf("%d\n", i);
    }
    printf("Go!\n");
    return 0;
}
