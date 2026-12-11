/* 참고 답안: 넓이 두 줄 --- 두 줄을 두 단계로 읽고, 해석한 개수를 함께 찍는다. */
#include <stdio.h>

int main(void)
{
    char line[100] = "";
    int w = 0;
    int h = 0;
    int got = 0;

    fgets(line, sizeof line, stdin);              /* 첫 줄 */
    got = sscanf(line, "%d %d", &w, &h);
    printf("parsed %d value(s): w=%d h=%d area=%d\n", got, w, h, w * h);

    line[0] = '\0';                               /* 둘째 줄: 그릇도 비워 두고 */
    /* 해석할 때마다 바닥을 다시 깐다 --- 빼면 */
    w = 0;
    /* 실패한 h 에 첫 줄의 4 가 남는다 */
    h = 0;
    fgets(line, sizeof line, stdin);
    got = sscanf(line, "%d %d", &w, &h);
    printf("parsed %d value(s): w=%d h=%d area=%d\n", got, w, h, w * h);
    return 0;
}
