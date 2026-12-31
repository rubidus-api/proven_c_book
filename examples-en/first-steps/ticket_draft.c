#include <stdio.h>

int main(void)
{
    char line[100] = "";
    int age = 0;

    printf("Age?\n");
    fgets(line, sizeof line, stdin);
    sscanf(line, "%d", &age);

    if (age >= 0) {
        printf("Price: 10000\n");
    } else if (age >= 65) {
        printf("Price: 5000\n");
    }
    return 0;
}
