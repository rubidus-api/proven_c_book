/* 참고 답안: 하드웨어에 닿지 않는 로직을 떼어 호스트에서 시험한다. UART 에서 한
   바이트씩 들어오는 글자를 줄로 모으는 상태 기계 --- CR, LF, CRLF 를 모두 줄 끝으로
   받고, 그릇보다 긴 줄은 자르지 않고 「너무 길다」로 버린 뒤 다음 줄 끝에서 다시
   시작한다. 칩 위에서는 인터럽트가 line_feed 를 부르고, 호스트에서는 시험이 부른다. */
#include <stdio.h>
#include <string.h>

enum { LINE_MAX = 8 };
enum feed { F_MORE, F_LINE, F_TOO_LONG };

struct line_asm {
    char buf[LINE_MAX + 1];
    size_t len;
    bool overflow, last_cr;
};

static enum feed line_feed(struct line_asm *a, char c)
{
    if (c == '\n' && a->last_cr) { a->last_cr = false; return F_MORE; }   /* CRLF 의 LF */
    a->last_cr = c == '\r';
    if (c == '\r' || c == '\n') {
        enum feed r = a->overflow ? F_TOO_LONG : F_LINE;
        a->buf[a->len] = '\0';
        a->len = 0;
        a->overflow = false;
        return r;
    }
    if (a->len == LINE_MAX) { a->overflow = true; return F_MORE; }        /* 자르지 않는다 */
    if (!a->overflow) a->buf[a->len++] = c;
    return F_MORE;
}

int main(void)
{
    const char *stream = "led on\r\nreset\nmuch-too-long-line\rok\r";
    struct line_asm a = { 0 };
    for (const char *p = stream; *p; p++) {
        switch (line_feed(&a, *p)) {
        case F_LINE:     printf("line \"%s\"\n", a.buf); break;
        case F_TOO_LONG: printf("dropped a line that was too long\n"); break;
        case F_MORE:     break;
        }
    }
    return 0;
}
