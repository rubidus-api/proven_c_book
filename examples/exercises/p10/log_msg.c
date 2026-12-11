/* 참고 답안: log_msg --- 앞에 수준 표시를 붙이고 나머지는 printf 와 같이
   쓰는 기록 함수. 가변 인자를 직접 풀지 않고 va_list 를 vfprintf 에 넘긴다. */
#include <stdarg.h>
#include <stdio.h>

[[gnu::format(printf, 2, 3)]]           /* GCC · Clang 확장: 서식 검사 */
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
