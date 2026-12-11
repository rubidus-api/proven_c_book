/* 참고 답안: join_path ---
   dir 과 name 을 '/' 로 이어 dst 에 담는다. 잘리면 실패로 알린다. */
#include <stdio.h>

[[nodiscard]]
bool join_path(char *dst, size_t cap, const char *dir, const char *name)
{
    int need = snprintf(dst, cap, "%s/%s", dir, name);
    /* 음수는 서식 오류, cap 이상은 「잘렸다」 --- 둘 다 쓰면 안 되는 경로다 */
    return need >= 0 && (size_t)need < cap;
}

int main(void)
{
    char buf[16];
    const char *names[] = {"a.txt", "a-very-long-name.txt"};
    for (int i = 0; i < 2; i++) {
        if (join_path(buf, sizeof buf, "/tmp", names[i]))
            printf("ok:   %s\n", buf);
        else
            printf("cut:  %s (would have been longer)\n", buf);
    }
    return 0;
}
