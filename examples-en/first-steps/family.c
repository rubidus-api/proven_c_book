#include <stdio.h>

int price_for(int age)
{
    if (age < 8) {
        return 0;
    }
    if (age < 65) {
        return 10000;
    }
    return 5000;
}

int main(void)
{
    int ages[4] = {5, 30, 41, 70};
    int total = 0;

    for (int i = 0; i < 4; i++) {
        total += price_for(ages[i]);
    }
    printf("Family of four: %d\n", total);
    return 0;
}
