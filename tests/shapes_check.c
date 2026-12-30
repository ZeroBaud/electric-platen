/* Lines and frames drawn as rectangles, at many sizes: every part lies in its cell, and arms that should meet a neighbour's do.
 * Prints "same" if all is right. */
#include "../src/line_shapes.h"
#include <stdio.h>
#include <string.h>

enum { MOST = 80 };
static unsigned char dots[2][MOST][MOST];

/* Draws a letter into one of two cells. Returns 0 if it is of another kind, -1 if a part lies outside. */
static int draw(int cell, uint32_t letter, int width, int height) {
    ShapePart parts[MOST_SHAPE_PARTS];
    const int count = line_shape(letter, width, height, parts);
    int number, row, column;
    memset(dots[cell], 0, sizeof dots[cell]);
    for (number = 0; number < count; ++number) {
        const ShapePart *part = &parts[number];
        if (part->left < 0 || part->top < 0 || part->right > width || part->bottom > height || part->left >= part->right || part->top >= part->bottom) return -1;
        for (row = part->top; row < part->bottom; ++row) for (column = part->left; column < part->right; ++column) dots[cell][row][column] = 1;
    }
    return count;
}

/* 1 if a cell's edge has the same dots as the facing edge of the other cell. */
static int edges_meet(int is_upright, int width, int height) {
    int place;
    for (place = 0; place < (is_upright ? width : height); ++place)
        if (is_upright ? dots[0][height - 1][place] != dots[1][0][place] : dots[0][place][width - 1] != dots[1][place][0]) return 0;
    return 1;
}

/* Tries pairs of letters that stand side by side or above each other in EP's frames. */
int main(void) {
    static const struct { uint32_t first, second; int is_upright; } pairs[] = {
        {0x250C, 0x2500, 0}, {0x2500, 0x2510, 0}, {0x250C, 0x2502, 1}, {0x2502, 0x2514, 1}, {0x251C, 0x2524, 0}, {0x252C, 0x2534, 1},
        {0x2554, 0x2550, 0}, {0x2550, 0x2557, 0}, {0x2554, 0x2551, 1}, {0x2551, 0x255D, 1}, {0x2560, 0x2563, 0}, {0x2566, 0x2569, 1},
        {0x2564, 0x2502, 1}, {0x2502, 0x2567, 1}, {0x256A, 0x2550, 0}, {0x256A, 0x2502, 1}, {0x256C, 0x256C, 0}, {0x256C, 0x256C, 1},
        {0x250F, 0x2501, 0}, {0x2503, 0x251B, 1}, {0x254B, 0x2501, 0}, {0x253C, 0x253C, 1}, {0x2588, 0x2588, 0}, {0x2588, 0x2588, 1},
        {0x255F, 0x2562, 0}, {0x2565, 0x2568, 1}, {0x255E, 0x2561, 0}
    };
    unsigned number, faults = 0;
    int width, height;
    uint32_t letter;
    for (width = 7; width <= 40; ++width) for (height = width * 3 / 2; height <= width * 2; height += 1 + width / 8) {
        for (letter = 0x2500; letter <= 0x259F; ++letter)
            if (draw(0, letter, width, height) < 0) { printf("%lx leaves its cell of %d by %d\n", (unsigned long)letter, width, height); ++faults; }
        for (number = 0; number < sizeof pairs / sizeof *pairs; ++number)
            if (draw(0, pairs[number].first, width, height) <= 0 || draw(1, pairs[number].second, width, height) <= 0 ||
                !edges_meet(pairs[number].is_upright, width, height)) {
                printf("%lx and %lx don't meet at %d by %d\n", (unsigned long)pairs[number].first, (unsigned long)pairs[number].second, width, height);
                ++faults;
            }
    }
    if (line_shape('A', 10, 20, NULL) || shade_percent(0x2592) != 50 || shade_percent('A')) { puts("ordinary letters"); ++faults; }
    if (!faults) puts("same");
    return faults != 0;
}
