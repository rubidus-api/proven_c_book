#include <stdio.h>

int main(void)
{
    const char *text = "  two   words ";
    int words = 1;

    for (int i = 0; text[i] != '\0'; i++) {
        if (text[i] == ' ') {
            words++;
        }
    }
    printf("words: %d\n", words);
    return 0;
}
