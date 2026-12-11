/* 참고 답안: count_lines ---
   getc 로 줄을 세고, 끝에 이른 까닭이 「파일 끝」인지 「읽기 오류」인지 가른다. */
#include <stdio.h>

/* 줄 수를 돌려준다. 읽기 오류면 -1. 마지막 줄에 개행이 없어도 한 줄로 센다. */
long count_lines(FILE *f)
{
    long lines = 0;
    int c, last = '\n';                     /* 빈 파일은 0 줄 */
    /* int 로 받는다 --- EOF 와 0xFF 를 가르려고 */
    while ((c = getc(f)) != EOF) {
        if (c == '\n')
            lines++;
        last = c;
    }
    if (ferror(f))                          /* EOF 가 돌아온 까닭을 묻는다 */
        return -1;
    if (last != '\n')                       /* 개행 없이 끝난 마지막 줄 */
        lines++;
    return lines;
}

int main(void)
{
    long n = count_lines(stdin);
    if (n < 0) {
        perror("count_lines");
        return 1;
    }
    printf("%ld\n", n);
    return 0;
}
