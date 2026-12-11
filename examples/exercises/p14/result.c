/* 참고 답안: 실패를 값으로 돌려준다. {err, value} 묶음을 돌려주고, value 는
   err 가 OK 일 때만 뜻이 있다. 실패해도 value 에는 정해진 값(0)만 둔다. */
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

enum err { OK, ERR_EMPTY, ERR_SYNTAX, ERR_RANGE };
struct port_result { enum err err; unsigned short value; };

[[nodiscard]] static struct port_result parse_port(const char *s)
{
    struct port_result r = { .err = ERR_EMPTY };
    if (s == nullptr || *s == '\0') return r;
    if (!isdigit((unsigned char)*s)) { r.err = ERR_SYNTAX; return r; }
    errno = 0;
    char *end;
    unsigned long v = strtoul(s, &end, 10);
    if (*end != '\0') { r.err = ERR_SYNTAX; return r; }
    if (errno == ERANGE || v == 0 || v > 65535) { r.err = ERR_RANGE; return r; }
    r.err = OK;
    r.value = (unsigned short)v;
    return r;
}

int main(void)
{
    static const char *const why[] = { "ok", "empty", "syntax", "range" };
    const char *in[] = { "8080", "", "80x", "-1", "70000", "0" };
    for (size_t i = 0; i < sizeof in / sizeof in[0]; i++) {
        struct port_result r = parse_port(in[i]);
        if (r.err == OK) printf("%-6s -> port %u\n", in[i], r.value);
        else             printf("%-6s -> error: %s\n", in[i], why[r.err]);
    }
    return 0;
}
