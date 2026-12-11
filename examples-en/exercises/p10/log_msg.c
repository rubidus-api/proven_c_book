/* Reference answer: log_msg --- a logging function that adds a level tag and
   otherwise works like printf. It does not unpack the arguments itself but
   hands the va_list to vfprintf. */
#include <stdarg.h>
#include <stdio.h>

[[gnu::format(printf, 2, 3)]]           /* GCC/Clang extension: format checking */
void log_msg(const char *level, const char *fmt, ...)
{
    va_list ap;
    va_start(ap);
    fprintf(stdout, "[%s] ", level);
    vfprintf(stdout, fmt, ap);
    fputc('\n', stdout);
    va_end(ap);
}

int main(void)
{
    log_msg("info", "loaded %d records from %s", 42, "db.csv");
    log_msg("warn", "disk %d%% full", 91);
    return 0;
}
