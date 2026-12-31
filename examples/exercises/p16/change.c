#include <stdio.h>

int main(void)
{
    char line[100] = "";
    int paid = 0;
    int price = 0;

    printf("Paid?\n");
    fgets(line, sizeof line, stdin);
    if (sscanf(line, "%d", &paid) != 1) {
        printf("That is not a number.\n");
        return 0;
    }
    printf("Price?\n");
    fgets(line, sizeof line, stdin);
    if (sscanf(line, "%d", &price) != 1) {
        printf("That is not a number.\n");
        return 0;
    }
    if (paid < price) {
        printf("Short by %d.\n", price - paid);
    } else {
        int change = paid - price;

        printf("5000: %d\n", change / 5000);
        change = change % 5000;
        printf("1000: %d\n", change / 1000);
        change = change % 1000;
        printf(" 500: %d\n", change / 500);
        change = change % 500;
        printf(" 100: %d\n", change / 100);
        change = change % 100;
        if (change > 0) {
            printf("Left over: %d\n", change);
        }
    }
    return 0;
}
