/* 참고 답안: best_of --- 학생 배열에서 점수가 가장 높은 학생을 값으로 돌려준다.
   이름 · 해 · 점수가 한 덩어리라 함께 움직이고, 함수는 값 셋을 한 번에 돌려준다. */
#include <stddef.h>
#include <stdio.h>

struct student {
    const char *name;
    int         year;
    double      score;
};

/* n 은 1 이상이어야 한다 */
static struct student best_of(const struct student *v, size_t n)
{
    struct student best = v[0];
    for (size_t i = 1; i < n; i++)
        if (v[i].score > best.score)
            best = v[i];                /* 통째로 복사된다 */
    return best;
}

int main(void)
{
    const struct student cls[] = {
        { .name = "Ada",   .year = 1815, .score = 88.0 },
        { .name = "Ken",   .year = 1943, .score = 92.5 },
        { .name = "Grace", .year = 1906, .score = 90.0 },
    };
    struct student b = best_of(cls, sizeof cls / sizeof cls[0]);
    printf("%s %d %.1f\n", b.name, b.year, b.score);
    return 0;
}
