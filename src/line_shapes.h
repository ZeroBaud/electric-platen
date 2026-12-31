#ifndef EP_LINE_SHAPES_H
#define EP_LINE_SHAPES_H
/* The letters that draw lines, frames and blocks, as rectangles in a cell of any size. A font's own ones leave gaps between
   rows, or blur. For screens that draw their letters themselves. */
#include <stdint.h>

typedef struct { int left, top, right, bottom; } ShapePart; /* In dots; right and bottom are the first ones outside. */
enum { MOST_SHAPE_PARTS = 12 };
/* Fills in the parts and returns how many, or 0 if the letter isn't of this kind. */
int line_shape(uint32_t letter, int width, int height, ShapePart parts[MOST_SHAPE_PARTS]);
int shade_percent(uint32_t letter); /* 25, 50 or 75 for the three gray blocks, else 0. */
#endif
