/* 참고 답안: 자르지 말고 거절한다. snprintf 가 돌려주는 「필요했던 길이」를
   보고, 버퍼 크기 이상이면 실패로 돌려준다. [[nodiscard]] 로 부르는 쪽이 결과를
   버리지 못하게 한다. */
#include <stdio.h>

[[nodiscard]]
static bool build_path(char *out, size_t cap, const char *dir, const char *name)
{
    int n = snprintf(out, cap, "%s/%s", dir, name);
    if (n < 0 || (size_t)n >= cap) {               /* 서식 오류이거나 잘렸다 */
        if (cap > 0) out[0] = '\0';                /* 반쯤 쓴 경로를 남기지 않는다 */
        return false;
    }
    return true;
}

int main(void)
{
    char path[24];
    const char *names[] = { "notes.txt", "a-rather-long-report-name.txt" };
    for (int i = 0; i < 2; i++) {
        if (build_path(path, sizeof path, "/srv/app", names[i]))
            printf("open \"%s\"\n", path);
        else
            printf("refused: \"%s\" does not fit in %zu bytes\n",
                   names[i], sizeof path);
    }
    return 0;
}
