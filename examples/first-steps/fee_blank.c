#include <stdio.h>

int main(void)
{
    char line[100] = "";
    int price = 0;

    printf("Price?\n");
    fgets(line, sizeof line, stdin);

    if (sscanf(line, "%d", &price) != 1 || price < 0) {
        printf("That is not a price.\n");
    } else if (price > 30000) {          /* here: 30000 should be free */
        printf("Shipping: 0\n");
    } else {
        printf("Shipping: 3000\n");
    }
    return 0;
}
