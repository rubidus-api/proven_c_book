#include <stdio.h>

/* Reads one amount. Returns 0 when the user is done or the input ends. */
int read_amount(void)
{
    char line[100] = "";
    int amount = 0;

    while (true) {
        printf("Amount? (0 to finish)\n");
        if (!fgets(line, sizeof line, stdin)) {
            return 0;
        }
        if (sscanf(line, "%d", &amount) == 1 && amount >= 0 && amount <= 1000000) {
            return amount;
        }
        printf("Please type a number from 0 to 1000000.\n");
    }
}

// [excerpt main]
int main(void)
{
    int amounts[100];
    int count = 0;

    while (count < 100) {
        int amount = read_amount();

        if (amount == 0) {
            break;
        }
        amounts[count] = amount;
        count++;
    }

    printf("Entries: %d\n", count);
    for (int i = 0; i < count; i++) {
        printf("%d\n", amounts[i]);
    }
    return 0;
}
// [/excerpt]
