/* Reference answer: xmacro --- write the list of colours in one place only, and
   generate the enum, the name table and the count from it. Adding a colour
   means changing one line. */
#include <stdio.h>

#define COLORS(X) \
    X(RED)        \
    X(GREEN)      \
    X(BLUE)

#define AS_ENUM(name) COLOR_##name,
#define AS_NAME(name) #name,

enum color { COLORS(AS_ENUM) COLOR_COUNT };

static const char *const color_names[] = { COLORS(AS_NAME) };

static_assert(sizeof color_names / sizeof color_names[0] == COLOR_COUNT,
              "name table and enum disagree");

int main(void)
{
    for (int c = 0; c < COLOR_COUNT; c++)
        printf("%d %s\n", c, color_names[c]);
    return 0;
}
