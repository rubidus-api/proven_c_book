/* 참고 답안: read_line ---
   길이를 모르는 한 줄을 끝까지 읽어 새로 할당한 문자열로 돌려준다.
   개행은 떼어 낸다. 파일 끝에서 읽은 것이 없거나, 할당이 실패하면 nullptr. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *read_line(FILE *f)
{
    size_t cap = 16, len = 0;
    char *buf = malloc(cap);
    if (buf == nullptr)
        return nullptr;
    int c;
    while ((c = getc(f)) != EOF && c != '\n') {
        if (len + 1 == cap) {               /* NUL 자리 하나를 늘 남긴다 */
            char *tmp = realloc(buf, cap * 2);
            /* buf 는 아직 살아 있다 --- 놓지 않고 푼다 */
            if (tmp == nullptr) {
                free(buf);
                return nullptr;
            }
            buf = tmp;
            cap *= 2;
        }
        buf[len++] = (char)c;
    }
    if (c == EOF && len == 0) {             /* 읽은 것 없이 끝났다 */
        free(buf);
        return nullptr;
    }
    buf[len] = '\0';
    return buf;
}

int main(void)
{
    char *line;
    while ((line = read_line(stdin)) != nullptr) {
        printf("%zu: %s\n", strlen(line), line);
        free(line);
    }
    return 0;
}
