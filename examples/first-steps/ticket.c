#include <stdio.h>

int main(void)
{
    char line[100] = "";
    int age = 0;

    printf("Age?\n");
    fgets(line, sizeof line, stdin);

    if (sscanf(line, "%d", &age) != 1) {
        printf("That is not a number.\n");
    } else if (age < 0) {
        printf("An age cannot be negative.\n");
    } else if (age < 8) {
        printf("Price: 0\n");
    } else if (age < 65) {
        printf("Price: 10000\n");
    } else {
        printf("Price: 5000\n");
    }
    return 0;
}
