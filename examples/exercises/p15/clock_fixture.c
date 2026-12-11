/* 참고 답안: 시각을 직접 읽는 함수는 시험의 준비물을 매번 바꾼다. 「지금」을
   인자로 받으면 시험은 고정된 시각을 넣고, 실제 프로그램만 시계를 읽는다. */
#include <stdio.h>
#include <string.h>
#include <time.h>

/* 남은 날을 문구로. now 를 밖에서 받는다 */
static const char *due_label(time_t due, time_t now)
{
    double left = difftime(due, now);
    if (left < 0) return "overdue";
    if (left < 86400) return "due today";
    return "later";
}

struct fixture { const char *why; time_t due, now; const char *want; };

int main(void)
{
    const time_t t0 = 1'700'000'000;                    /* 고정된 시각: 픽스처 */
    const struct fixture F[] = {
        { "한 시간 지났다",   t0 - 3600,      t0, "overdue" },
        { "한 시간 남았다",   t0 + 3600,      t0, "due today" },
        { "★ 꼭 하루 남았다 --- 경계", t0 + 86400, t0, "later" },
        { "이틀 남았다",     t0 + 2 * 86400, t0, "later" },
    };
    int failed = 0;
    for (size_t i = 0; i < sizeof F / sizeof F[0]; i++) {
        const char *got = due_label(F[i].due, F[i].now);
        bool ok = strcmp(got, F[i].want) == 0;
        printf("  %s %s: %s\n", ok ? "ok  " : "FAIL", F[i].why, got);
        failed += !ok;
    }
    printf("실제 프로그램: 지금 기준: %s\n", due_label(time(nullptr) + 7 * 86400, time(nullptr)));
    return failed;
}
