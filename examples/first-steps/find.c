#include <stdio.h>

int main(void)
{
    int seats[6] = {12, 7, 30, 7, 4, 19};
    int wanted = 4;
    bool found = false;
    int where = 0;

    for (int i = 0; i < 6; i++) {
        if (seats[i] == wanted) {
            found = true;
            where = i;
            break;
        }
    }

    if (found) {
        printf("%d is in place %d.\n", wanted, where);
    } else {
        printf("%d is not here.\n", wanted);
    }
    return 0;
}
