/* 참고 답안: reverse_str --- 문자열을 제자리에서 뒤집는다. */
#include <stdio.h>
#include <string.h>

void reverse_str(char *s)
{
    /* 끝 표시는 셈에 들지 않고, 자리도 옮기지 않는다 */
    size_t n = strlen(s);
    for (size_t i = 0; i < n / 2; i++) {
        char t = s[i];
        s[i] = s[n - 1 - i];
        s[n - 1 - i] = t;
    }
}

int main(void)
{
    char empty[] = "";
    char one[] = "a";
    char two[] = "ab";
    /* 리터럴을 가리키는 포인터가 아니라 배열이어야 고칠 수 있다 */
    char word[] = "hello";

    reverse_str(empty);
    reverse_str(one);
    reverse_str(two);
    reverse_str(word);
    printf("[%s] [%s] [%s] [%s]\n", empty, one, two, word);
    return 0;
}
