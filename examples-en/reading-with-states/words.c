#include <stdio.h>

int main(void)
{
    const char *text = "  two   words ";
    int words = 0;
    bool inside = false;

    for (int i = 0; text[i] != '\0'; i++) {
        if (text[i] == ' ') {
            inside = false;
        } else if (!inside) {
            inside = true;
            words++;
        }
    }
    printf("words: %d\n", words);
    return 0;
}
