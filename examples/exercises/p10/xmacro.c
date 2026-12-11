/* 참고 답안: xmacro --- 색 목록을 한 곳에만 적고, 그 목록에서
   열거형 · 이름 표 · 개수를 만든다. 색을 더할 때 고칠 곳은 한 줄이다. */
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
