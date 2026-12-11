/* 참고 답안: format_alloc --- printf 꼴의 서식으로 필요한 크기만큼
   할당한 문자열을 돌려준다. vsnprintf 로 크기를 재고 다시 써야 하므로,
   va_list 를 두 번 훑기 위해 va_copy 로 사본을 만든다. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

char *format_alloc(const char *fmt, ...)
{
    va_list ap, again;
    va_start(ap);
    va_copy(again, ap);                     /* 둘째 걸음을 위한 사본 */
    int n = vsnprintf(nullptr, 0, fmt, ap); /* 크기만 잰다 */
    va_end(ap);
    char *s = nullptr;
    if (n >= 0 && (s = malloc((size_t)n + 1)) != nullptr)
        vsnprintf(s, (size_t)n + 1, fmt, again);
    va_end(again);                          /* 사본도 va_end 한다 */
    return s;
}

int main(void)
{
    char *s = format_alloc("%s has %d items (%.1f%%)", "cart", 3, 37.5);
    if (!s)
        return 1;
    puts(s);
    free(s);
    return 0;
}
