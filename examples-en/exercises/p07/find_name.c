#include <stdio.h>
#include <string.h>

int find_name(const char *const names[], int count, const char *wanted)
{
    for (int i = 0; i < count; i++) {
        if (strcmp(names[i], wanted) == 0) {
            return i;
        }
    }
    return -1;
}

int main(void)
{
    const char *const menu[] = { "tea", "coffee", "milk" };
    char typed[] = "milk";

    printf("%d\n", find_name(menu, 3, typed));
    printf("%d\n", find_name(menu, 3, "mil"));
    printf("%d\n", find_name(menu, 0, "tea"));
    return 0;
}
