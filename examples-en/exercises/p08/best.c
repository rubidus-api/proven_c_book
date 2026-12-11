/* Reference answer: best_of --- return the student with the highest
   score, by value. Name, year and score form one unit, so they move
   together, and the function returns all three values at once. */
#include <stddef.h>
#include <stdio.h>

struct student {
    const char *name;
    int         year;
    double      score;
};

/* n must be at least 1 */
static struct student best_of(const struct student *v, size_t n)
{
    struct student best = v[0];
    for (size_t i = 1; i < n; i++)
        if (v[i].score > best.score)
            best = v[i];                /* copied as a whole */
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
