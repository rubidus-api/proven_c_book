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

int total_of(int amounts[], int count)
{
    int total = 0;

    for (int i = 0; i < count; i++) {
        total += amounts[i];
    }
    return total;
}

/* count must be at least 1 */
int largest_of(int amounts[], int count)
{
    int largest = amounts[0];

    for (int i = 1; i < count; i++) {
        if (amounts[i] > largest) {
            largest = amounts[i];
        }
    }
    return largest;
}

/* count must be at least 1 */
int smallest_of(int amounts[], int count)
{
    int smallest = amounts[0];

    for (int i = 1; i < count; i++) {
        if (amounts[i] < smallest) {
            smallest = amounts[i];
        }
    }
    return smallest;
}

int small_ones(int amounts[], int count)
{
    int small = 0;

    for (int i = 0; i < count; i++) {
        if (amounts[i] < 1000) {
            small++;
        }
    }
    return small;
}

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
    if (count > 0) {
        printf("Total: %d\n", total_of(amounts, count));
        printf("Average: %d\n", total_of(amounts, count) / count);
        printf("Under 1000: %d\n", small_ones(amounts, count));
        printf("Smallest: %d\n", smallest_of(amounts, count));
        printf("Largest: %d\n", largest_of(amounts, count));
    }
    return 0;
}
