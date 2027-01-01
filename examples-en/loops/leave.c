/* Two words that cut a pass short --- break leaves the loop, continue goes to the next pass */
#include <stdio.h>

int main(void)
{
    /* break: stop at the first answer */
    int found = 0;
    for (int n = 20; n <= 30; n++) {
        if (n % 7 == 0) {
            found = n;
            break;                  /* out of the loop, to the statement after it */
        }
        printf("looked at %d\n", n);
    }
    printf("first multiple of 7: %d\n\n", found);

    /* continue: skip only this one */
    int sum = 0;
    for (int n = 1; n <= 10; n++) {
        if (n % 3 == 0)
            continue;               /* skip the rest and go to n++ */
        sum += n;
    }
    printf("sum of 1..10 without multiples of 3: %d\n", sum);
    return 0;
}
