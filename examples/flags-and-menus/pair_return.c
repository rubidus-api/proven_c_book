#include <stdio.h>

/* Prints the first pair that costs exactly budget. Returns whether there was one. */
bool show_pair(int prices[], int count, int budget)
{
    for (int i = 0; i < count; i++) {
        for (int j = i + 1; j < count; j++) {
            if (prices[i] + prices[j] == budget) {
                printf("%d and %d\n", prices[i], prices[j]);
                return true;
            }
        }
    }
    return false;
}

int main(void)
{
    int prices[5] = { 1200, 3500, 2800, 1500, 2200 };
    int budgets[3] = { 5000, 2700, 9000 };

    for (int k = 0; k < 3; k++) {
        if (!show_pair(prices, 5, budgets[k])) {
            printf("No two of them cost %d.\n", budgets[k]);
        }
    }
    return 0;
}
