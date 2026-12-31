#include <stdio.h>

int largest_of(int numbers[], int count)
{
    int largest = numbers[0];

    for (int i = 1; i < count; i++) {
        if (numbers[i] > largest) {
            largest = numbers[i];
        }
    }
    return largest;
}

int main(void)
{
    int temps[5] = {-3, -8, -1, -5, -4};
    int scores[3] = {70, 95, 88};

    printf("Highest: %d\n", largest_of(temps, 5));
    printf("Best: %d\n", largest_of(scores, 3));
    return 0;
}
