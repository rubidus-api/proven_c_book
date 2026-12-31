#include <stdio.h>
#include <string.h>

bool same_place(const char *a, const char *b)
{
    return a == b;
}

bool same_text(const char *a, const char *b)
{
    int i = 0;
    while (a[i] != '\0' && a[i] == b[i]) {
        i++;
    }
    return a[i] == b[i];        /* did both end here? */
}

int main(void)
{
    char saved[] = "tea";
    char typed[] = "tea";

    printf("same place: %d\n", same_place(saved, typed));
    printf("same text:  %d\n", same_text(saved, typed));
    printf("strcmp == 0: %d\n", strcmp(saved, typed) == 0);

    printf("tea before tap: %d\n", strcmp("tea", "tap") < 0);
    printf("tea before team: %d\n", strcmp("tea", "team") < 0);
    printf("Tea and tea: %d\n", strcmp("Tea", "tea") == 0);
    return 0;
}
