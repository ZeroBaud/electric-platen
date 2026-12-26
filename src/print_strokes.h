#ifndef EP_PRINT_STROKES_H
#define EP_PRINT_STROKES_H
/* Draws frames and rules as real lines through the middle of their box-drawing letters' places. */
#include "print_pages.h"

/* Where the paper is: `width` dots for `paper` twips. The same number for both gives places in twips. */
typedef struct { int32_t left, top; int32_t width, paper; } StrokePlace;
typedef void (*StrokePaint)(void *context, int32_t left, int32_t top, int32_t right, int32_t bottom);
int32_t stroke_dots(const StrokePlace *place, int32_t twips); /* Twips to the nearest dot. */
int is_stroke(uint16_t letter); /* 1 for the letters that frames are made of. */
void strokes_paint(const PrintRun *run, const StrokePlace *place, StrokePaint paint, void *context);
#endif
