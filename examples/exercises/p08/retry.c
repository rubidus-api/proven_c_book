/* 참고 답안: 이름 붙은 인자 --- 옵션 구조체 + 지정 초기화 + 복합 리터럴.
   적지 않은 멤버는 0 이므로, 0 이 뜻이 통하는 기본값이 되게 필드를 정한다. */
#include <stdio.h>

struct retry_opts {
    int         tries;                  /* 0 이면 기본 3 번 */
    int         delay_ms;               /* 0 이면 기다리지 않는다 */
    bool        quiet;                  /* 기본은 알린다 */
    const char *what;                   /* 널이면 "작업" */
};

static void retry_(struct retry_opts o)
{
    int tries = o.tries > 0 ? o.tries : 3;
    const char *what = o.what != nullptr ? o.what : "job";
    if (!o.quiet)
        printf("%s: %d tries, %d ms apart\n", what, tries, o.delay_ms);
}

#define retry(...) retry_((struct retry_opts){ __VA_ARGS__ })

int main(void)
{
    retry();                                        /* 전부 기본값 */
    retry(.what = "upload", .tries = 5);            /* 순서 무관 */
    retry(.delay_ms = 250, .what = "fetch");
    retry(.quiet = true);                           /* 아무것도 찍지 않는다 */
    return 0;
}
