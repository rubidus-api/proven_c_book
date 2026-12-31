#include <stdio.h>

int main(void)
{
    int a[6] = {12, 7, 30, 4, 19, 7};
    bool twice = false;

    for (int i = 0; i < 6; i++) {
        for (int j = i + 1; j < 6; j++) {
            if (a[i] == a[j]) {
                twice = true;
            }
        }
    }
    if (twice) {
        printf("Yes.\n");
    } else {
        printf("No.\n");
    }
    return 0;
}
