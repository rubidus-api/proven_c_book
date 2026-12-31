#include <stdio.h>

int main(void)
{
    char line[100] = "";
    int secret = 37;
    int tries = 0;
    bool found = false;

    while (!found) {
        int guess = 0;

        printf("Guess?\n");
        if (!fgets(line, sizeof line, stdin)) {
            break;                        /* no more input: do not ask forever */
        }
        if (sscanf(line, "%d", &guess) != 1) {
            printf("Please type a number.\n");
        } else {
            tries++;
            if (guess < secret) {
                printf("Higher.\n");
            } else if (guess > secret) {
                printf("Lower.\n");
            } else {
                found = true;
            }
        }
    }

    if (found) {
        printf("Correct after %d tries.\n", tries);
    } else {
        printf("No more input. Goodbye.\n");
    }
    return 0;
}
