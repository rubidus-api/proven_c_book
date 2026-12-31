#include <stdio.h>

enum { ROWS = 5, COLS = 7, QUEUE_MAX = ROWS * COLS };

struct place {
    int row;
    int col;
};

struct queue {
    struct place items[QUEUE_MAX];
    int first;
    int count;                      /* tells full from empty */
};

bool put(struct queue *q, struct place p)
{
    if (q->count == QUEUE_MAX) {
        return false;
    }
    q->items[(q->first + q->count) % QUEUE_MAX] = p;
    q->count++;
    return true;
}

bool take(struct queue *q, struct place *out)
{
    if (q->count == 0) {
        return false;
    }
    *out = q->items[q->first];
    q->first = (q->first + 1) % QUEUE_MAX;
    q->count--;
    return true;
}

int main(void)
{
    const char *maze[ROWS] = { "..#....", ".##.##.", "....#..", ".##...#", "...#..." };
    int steps[ROWS][COLS];
    struct queue waiting = { 0 };
    struct place here = { 0 };

    for (int r = 0; r < ROWS; r++) {
        for (int c = 0; c < COLS; c++) {
            steps[r][c] = -1;
        }
    }
    steps[0][0] = 0;
    put(&waiting, (struct place){ .row = 0, .col = 0 });
    while (take(&waiting, &here)) {
        const struct place next[4] = {
            { here.row - 1, here.col }, { here.row + 1, here.col },
            { here.row, here.col - 1 }, { here.row, here.col + 1 },
        };
        for (int i = 0; i < 4; i++) {
            int r = next[i].row;
            int c = next[i].col;

            if (r < 0 || r >= ROWS || c < 0 || c >= COLS) {
                continue;
            }
            if (maze[r][c] == '.' && steps[r][c] < 0) {
                steps[r][c] = steps[here.row][here.col] + 1;
                put(&waiting, next[i]);   /* each place enters once: never full */
            }
        }
    }
    for (int r = 0; r < ROWS; r++) {
        for (int c = 0; c < COLS; c++) {
            if (steps[r][c] < 0) {
                printf("  %c", maze[r][c] == '#' ? '#' : '?');
            } else {
                printf("%3d", steps[r][c]);
            }
        }
        printf("\n");
    }
    return 0;
}
