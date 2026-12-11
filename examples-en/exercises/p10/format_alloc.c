/* Reference answer: format_alloc --- return a string allocated at exactly the
   size a printf-style format needs. vsnprintf measures the size and then
   writes, so to walk the va_list twice, make a copy with va_copy. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

char *format_alloc(const char *fmt, ...)
{
    va_list ap, again;
    va_start(ap);
    va_copy(again, ap);                     /* a copy for the second pass */
    int n = vsnprintf(nullptr, 0, fmt, ap); /* only measure */
    va_end(ap);
    char *s = nullptr;
    if (n >= 0 && (s = malloc((size_t)n + 1)) != nullptr)
        vsnprintf(s, (size_t)n + 1, fmt, again);
    va_end(again);                          /* the copy needs va_end too */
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
