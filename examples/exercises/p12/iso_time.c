/* 참고 답안: iso_time --- time_t 를 UTC 의 「2026-12-11T09:30:00Z」 꼴로 적는다.
   strftime 이 0 을 돌려주면 버퍼가 작은 것이니 실패로 알린다. */
#include <stdio.h>
#include <time.h>

bool iso_time(time_t t, char *buf, size_t cap)
{
    struct tm tm;
    if (!gmtime_r(&t, &tm))                 /* 정적 버퍼를 쓰지 않는 판 */
        return false;
    return strftime(buf, cap, "%Y-%m-%dT%H:%M:%SZ", &tm) != 0;
}

int main(void)
{
    char big[32], small[8];
    if (iso_time(0, big, sizeof big))
        printf("%s\n", big);
    bool ok = iso_time(0, small, sizeof small);
    printf("small buffer: %s\n", ok ? "ok" : "refused");
    return 0;
}
