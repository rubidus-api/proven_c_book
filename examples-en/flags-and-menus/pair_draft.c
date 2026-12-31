#include <stdio.h>

int main(void)
{
    int prices[5] = { 1200, 3500, 2800, 1500, 2200 };
    int budget = 5000;
    int looked = 0;

    for (int i = 0; i < 5; i++) {
        for (int j = i + 1; j < 5; j++) {
            looked++;
            if (prices[i] + prices[j] == budget) {
                printf("%d and %d\n", prices[i], prices[j]);
                break;
            }
        }
    }
    printf("Looked at %d pairs.\n", looked);
    return 0;
}
