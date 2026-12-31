#include <stdio.h>

enum { ROWS = 5, COLS = 7, STACK_MAX = ROWS * COLS };

struct place {
    int row;
    int col;
};

/* Fills every '.' that can be reached from here. No recursion: the stack is ours. */
int fill(char grid[ROWS][COLS + 1], int row, int col)
{
    struct place waiting[STACK_MAX];
    int count = 0;
    int filled = 0;

    if (grid[row][col] != '.') {
        return 0;
    }
    grid[row][col] = '~';
    waiting[count] = (struct place){ row, col };
    count++;
    while (count > 0) {
        count--;
        struct place here = waiting[count];
        const int step[4][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };

        filled++;
        for (int i = 0; i < 4; i++) {
            int r = here.row + step[i][0];
            int c = here.col + step[i][1];

            if (r >= 0 && r < ROWS && c >= 0 && c < COLS && grid[r][c] == '.') {
                grid[r][c] = '~';          /* marked when put in: each goes in once */
                waiting[count] = (struct place){ r, c };
                count++;
            }
        }
    }
    return filled;
}

int main(void)
{
    char grid[ROWS][COLS + 1] = {
        "..#....",
        ".##.##.",
        "....#..",
        "#######",
        ".......",
    };

    printf("filled %d\n", fill(grid, 0, 0));
    for (int r = 0; r < ROWS; r++) {
        printf("%s\n", grid[r]);
    }
    return 0;
}
