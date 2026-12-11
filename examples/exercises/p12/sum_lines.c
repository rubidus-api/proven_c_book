/* 참고 답안: sum_lines --- 표준 입력에서 한 줄에 정수 하나씩 읽어 더한다.
   숫자가 아닌 줄은 줄 번호와 함께 알리고 건너뛴다. 합이 넘치면 멈춘다. */
#include <errno.h>
#include <stdckdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    char line[128];
    long long sum = 0;
    unsigned lineno = 0;
    while (fgets(line, sizeof line, stdin)) {
        lineno++;
        line[strcspn(line, "\n")] = '\0';   /* 줄바꿈을 떼어 낸다 */
        char *end;
        errno = 0;
        long long v = strtoll(line, &end, 10);
        if (end == line || *end != '\0' || errno == ERANGE) {
            fprintf(stderr, "line %u: not a number: \"%s\"\n", lineno, line);
            continue;
        }
        if (ckd_add(&sum, sum, v)) {
            fprintf(stderr, "line %u: sum overflows\n", lineno);
            return 1;
        }
    }
    if (ferror(stdin))
        return 1;
    printf("sum = %lld\n", sum);
    return 0;
}
