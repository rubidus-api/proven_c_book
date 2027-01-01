/* The same number of reads, in a different order --- ask the machine about the gap.
   * This example measures time, so its numbers differ by machine and by run.
     No absolute times are printed, only the *ratio*. The conclusion is what lasts. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>

#define N     (4u << 20)      /* 4M elements = 16 MiB --- larger than the cache */
#define TOUCH 1500000         /* both ways read exactly this many values */
#define ROUNDS 3

static uint32_t *neighbour;   /* next place = the slot right beside */
static uint32_t *shuffled;    /* next place = a shuffled slot */
static uint32_t *data;
static volatile uint64_t sink;

static uint64_t rng = 0x2545F4914F6CDD1DULL;
static uint32_t rnd(void)
{ rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)(rng >> 32); }

/* follow a chain. Whichever chain is given, the instructions are the same */
static double follow(const uint32_t *next)
{
    clock_t t0 = clock();
    uint64_t acc = 0;
    uint32_t p = 0;
    for (uint32_t i = 0; i < TOUCH; i++) { acc += data[p]; p = next[p]; }
    clock_t t1 = clock();
    sink = acc;
    return (double)(t1 - t0);
}

static int cmp(const void *a, const void *b)
{ double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }

int main(void)
{
    data = malloc((size_t)N * sizeof *data);
    neighbour = malloc((size_t)N * sizeof *neighbour);
    shuffled = malloc((size_t)N * sizeof *shuffled);
    if (!data || !neighbour || !shuffled) { puts("out of memory"); return 1; }

    for (uint32_t i = 0; i < N; i++) {
        data[i] = i;
        neighbour[i] = (i + 1) % N;
        shuffled[i] = i;
    }
    /* build one cycle through the whole array so the machine cannot guess ahead */
    for (uint32_t i = N - 1; i > 0; i--) {
        uint32_t j = rnd() % i;
        uint32_t t = shuffled[i]; shuffled[i] = shuffled[j]; shuffled[j] = t;
    }

    double a[ROUNDS], b[ROUNDS];
    follow(neighbour); follow(shuffled);          /* warm-up --- the first round is discarded */
    for (int r = 0; r < ROUNDS; r++) { a[r] = follow(neighbour); b[r] = follow(shuffled); }
    qsort(a, ROUNDS, sizeof *a, cmp);
    qsort(b, ROUNDS, sizeof *b, cmp);

    double in_order = a[ROUNDS / 2], scattered = b[ROUNDS / 2];   /* median */

    printf("the array holds %u values; each run reads %d of them.\n\n", N, TOUCH);
    puts("both runs go through the same function;");
    puts("only the order of the addresses differs.\n");
    if (in_order > 0.0)
        printf("scattered order took %.1f times as long as sequential order\n",
               scattered / in_order);
    else
        puts("the clock is too coarse on this machine to tell them apart");
    puts("\n(no absolute times are printed: they differ by machine and by run.");
    puts(" what stays is the ratio, and the reason for it.)");

    free(shuffled); free(neighbour); free(data);
    return 0;
}
