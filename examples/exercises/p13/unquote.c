/* 참고 답안: 따옴표로 시작한 칸 하나를 읽는다. 안의 쉼표는 글자이고 "" 는 "
   하나다. 닫는 따옴표 없이 줄이 끝나면 unclosed quote, 닫은 뒤에 쉼표나 줄 끝이
   아닌 것이 오면 stray quote 다. */
#include <stdio.h>

static const char *unquote(const char *p, char *out, size_t cap, const char **rest)
{
    size_t n = 0;
    p++;                                                   /* 여는 따옴표 */
    for (;;) {
        if (*p == '\0' || *p == '\n' || (*p == '\r' && p[1] == '\n'))
            return "unclosed quote";
        if (*p == '"') {
            if (p[1] != '"') { p++; break; }               /* 닫는 따옴표 */
            p++;                                           /* "" 는 글자 " 하나 */
        }
        if (n + 1 >= cap) return "cell too long";
        out[n++] = *p++;
    }
    out[n] = '\0';
    while (*p == ' ' || *p == '\t') p++;
    if (*p != ',' && *p != '\0' && *p != '\n' && !(*p == '\r' && p[1] == '\n'))
        return "stray quote";
    *rest = p;
    return nullptr;
}

int main(void)
{
    const char *in[] = {
        "\"12\",3", "\"1,5\"", "\"say \"\"hi\"\"\" ,", "\"open", "\"a\"b,", "\"\"",
    };
    for (size_t i = 0; i < sizeof in / sizeof in[0]; i++) {
        char cell[32];
        const char *rest = nullptr;
        const char *err = unquote(in[i], cell, sizeof cell, &rest);
        if (err)
            printf("%-18s error: %s\n", in[i], err);
        else
            printf("%-18s cell [%s], next '%c'\n", in[i], cell,
                   *rest ? *rest : '$');
    }
    return 0;
}
