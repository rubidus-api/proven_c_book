#include <stdio.h>

int main(void)
{
    char line[100] = "";
    int secret = 37;
    bool found = false;

    while (!found) {
        int guess = 0;

        printf("Guess?\n");
        if (fgets(line, sizeof line, stdin) && sscanf(line, "%d", &guess) == 1) {
            if (guess < secret) {
                printf("Higher.\n");
            } else if (guess > secret) {
                printf("Lower.\n");
            } else {
                printf("Correct.\n");
                found = true;
            }
        }
    }
    return 0;
}
