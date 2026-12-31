#include <stdio.h>

int main(void)
{
    int left = 5000;

    printf("Hours: %d\n", left / 3600);
    left = left % 3600;
    printf("Minutes: %d\n", left / 60);
    left = left % 60;
    printf("Seconds: %d\n", left);
    return 0;
}
