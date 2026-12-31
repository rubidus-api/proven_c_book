#include <stdio.h>

int main(void)
{
    int prices[5] = { 1200, 3500, 2800, 1500, 2200 };
    int budget = 5000;
    int looked = 0;
    bool found = false;

    for (int i = 0; i < 5 && !found; i++) {
        for (int j = i + 1; j < 5 && !found; j++) {
            looked++;
            if (prices[i] + prices[j] == budget) {
                printf("%d and %d\n", prices[i], prices[j]);
                found = true;
            }
        }
    }
    if (!found) {
        printf("No two of them cost %d.\n", budget);
    }
    printf("Looked at %d pairs.\n", looked);
    return 0;
}
