#include <stdio.h>

enum state { START, HOUR, COLON, MINUTE, DONE };

/* "7:05" -> 425. Returns -1 when the text is not a time of day. */
int read_clock(const char *text)
{
    enum state now = START;
    int hour = 0;
    int minute = 0;

    for (int i = 0; text[i] != '\0'; i++) {
        char c = text[i];
        bool digit = c >= '0' && c <= '9';

        switch (now) {
        case START:
            if (!digit) {
                return -1;
            }
            hour = c - '0';
            now = HOUR;
            break;
        case HOUR:
            if (c == ':') {
                now = COLON;
            } else if (!digit || hour * 10 + (c - '0') > 23) {
                return -1;
            } else {
                hour = hour * 10 + (c - '0');
            }
            break;
        case COLON:
            if (c < '0' || c > '5') {
                return -1;
            }
            minute = (c - '0') * 10;
            now = MINUTE;
            break;
        case MINUTE:
            if (!digit) {
                return -1;
            }
            minute += c - '0';
            now = DONE;
            break;
        case DONE:
            return -1;                    /* something after the time */
        }
    }
    return now == DONE ? hour * 60 + minute : -1;
}

int main(void)
{
    const char *const tests[] = { "7:05", "23:40", "0:00", "24:00", "7:5", "7:60", "7:05pm", "", ":30" };

    for (int i = 0; i < 9; i++) {
        printf("[%s] %d\n", tests[i], read_clock(tests[i]));
    }
    return 0;
}
