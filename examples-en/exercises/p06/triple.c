#include <stdio.h>

bool show_three(int prices[], int count, int budget)
{
    for (int i = 0; i < count; i++) {
        for (int j = i + 1; j < count; j++) {
            for (int k = j + 1; k < count; k++) {
                if (prices[i] + prices[j] + prices[k] == budget) {
                    printf("%d, %d, %d\n", prices[i], prices[j], prices[k]);
                    return true;
                }
            }
        }
    }
    return false;
}

int main(void)
{
    int prices[5] = { 1200, 3500, 2800, 1500, 2200 };

    if (!show_three(prices, 5, 6500)) {
        printf("none for 6500\n");
    }
    if (!show_three(prices, 5, 10000)) {
        printf("none for 10000\n");
    }
    return 0;
}
