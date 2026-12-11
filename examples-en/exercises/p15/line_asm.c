/* Reference answer: split off the logic that touches no hardware and test it on
   the host. A state machine gathering characters that arrive one byte at a time
   from a UART into lines --- CR, LF and CRLF all end a line, and a line longer
   than the buffer is dropped as "too long" rather than truncated, starting
   afresh at the next line end. On the chip an interrupt calls line_feed; on the
   host a test does. */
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
    if (c == '\n' && a->last_cr) { a->last_cr = false; return F_MORE; }   /* the LF of a CRLF */
    a->last_cr = c == '\r';
    if (c == '\r' || c == '\n') {
        enum feed r = a->overflow ? F_TOO_LONG : F_LINE;
        a->buf[a->len] = '\0';
        a->len = 0;
        a->overflow = false;
        return r;
    }
    if (a->len == LINE_MAX) { a->overflow = true; return F_MORE; }        /* do not truncate */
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
