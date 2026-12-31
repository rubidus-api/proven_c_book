#include <stdio.h>

int main(void)
{
    char line[100] = "";
    int year = 0;

    printf("Year?\n");
    fgets(line, sizeof line, stdin);
    if (sscanf(line, "%d", &year) != 1) {
        printf("That is not a number.\n");
        return 0;
    }
    if (year % 400 == 0) {
        printf("Leap year.\n");
    } else if (year % 100 == 0) {
        printf("Common year.\n");
    } else if (year % 4 == 0) {
        printf("Leap year.\n");
    } else {
        printf("Common year.\n");
    }
    return 0;
}
