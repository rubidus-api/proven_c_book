#include <stdio.h>

int main(void)
{
    char line[100] = "";
    int age = 0;

    printf("Age?\n");
    fgets(line, sizeof line, stdin);
    sscanf(line, "%d", &age);
    printf("You typed %d.\n", age);
    return 0;
}
