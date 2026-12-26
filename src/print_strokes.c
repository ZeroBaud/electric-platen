/* Draws frames as lines, as described in print_strokes.h: the same for the preview and for a PDF file. */
#include "print_strokes.h"
#include <stdint.h>

enum { GOES_LEFT = 1, GOES_RIGHT = 2, GOES_UP = 4, GOES_DOWN = 8 };
enum { STROKE_THIN, STROKE_THICK, STROKE_DOUBLE };

/* Which ways a letter's lines go from its middle, or 0 if it isn't one of a frame; and how they look. */
static int ways_of(uint16_t letter, int *look) {
    static const uint8_t ways[] = {3, 12, 10, 9, 6, 5, 11, 7, 14, 13, 15};
    static const uint16_t strokes[3][sizeof ways] = {
        {0x2500, 0x2502, 0x250C, 0x2510, 0x2514, 0x2518, 0x252C, 0x2534, 0x251C, 0x2524, 0x253C},
        {0x2501, 0x2503, 0x250F, 0x2513, 0x2517, 0x251B, 0x2533, 0x253B, 0x2523, 0x252B, 0x254B},
        {0x2550, 0x2551, 0x2554, 0x2557, 0x255A, 0x255D, 0x2564, 0x2567, 0x2560, 0x2563, 0x256A}
    };
    unsigned number;
    if (letter < 0x2500 || letter > 0x256C) return 0;
    for (*look = STROKE_THIN; *look <= STROKE_DOUBLE; ++*look)
        for (number = 0; number < sizeof ways; ++number) if (strokes[*look][number] == letter) return ways[number];
    return 0;
}

int is_stroke(uint16_t letter) { int look; return ways_of(letter, &look) != 0; }

int32_t stroke_dots(const StrokePlace *place, int32_t twips) {
    if (place->width == place->paper) return twips;
    return (twips * place->width + (twips < 0 ? -place->paper : place->paper) / 2) / place->paper; /* Fits: a paper has at most 31680 twips. */
}

/* What the drawing of one letter needs. */
typedef struct {
    StrokePaint paint;
    void *context;
    int ways;
    int32_t pen, spread;             /* How wide its lines are, and how far each of two is from the middle. */
    int32_t from, to, top, bottom;   /* Its place, */
    int32_t middle, center;          /* and the left and upper edge of a line through the middle. */
} Stroke;

/* Draws the lines on one side: 0 for a single line, or -1 and 1 for the two of a double one. Each of the two ends where it
   meets its own partner, so that corners stay open inside. */
static void paint_side(const Stroke *stroke, int side) {
    const int ways = stroke->ways, crosses = (ways & 3) == 3, is_corner = (ways & 12) && !crosses, goes_through = (ways & 12) == 12;
    const int32_t away = side * stroke->spread, pen = stroke->pen;
    if (ways & 3) {
        int32_t turn = 0;
        if (is_corner && goes_through) turn = ways & GOES_RIGHT ? stroke->spread : -stroke->spread; /* A row of a table begins at the inner line. */
        else if (is_corner && side) turn = ((ways & GOES_DOWN ? side < 0 : side > 0) ? 1 : -1) * (ways & GOES_RIGHT ? -1 : 1) * stroke->spread;
        stroke->paint(stroke->context, ways & GOES_LEFT ? stroke->from : stroke->middle + turn, stroke->center + away,
                      ways & GOES_RIGHT ? stroke->to : stroke->middle + turn + pen, stroke->center + away + pen);
    }
    if ((ways & 12) && !(crosses && side > 0)) { /* The lines of a table's columns that join a double frame are single. */
        const int32_t left = stroke->middle + (crosses ? 0 : away);
        int32_t turn = 0;
        if (crosses) turn = ways & GOES_DOWN ? stroke->spread : -stroke->spread;
        else if (is_corner && side) turn = ((ways & GOES_RIGHT ? side < 0 : side > 0) ? 1 : -1) * (ways & GOES_DOWN ? -1 : 1) * stroke->spread;
        stroke->paint(stroke->context, left, ways & GOES_UP ? stroke->top : stroke->center + turn, left + pen,
                      ways & GOES_DOWN ? stroke->bottom : stroke->center + turn + pen);
    }
}

void strokes_paint(const PrintRun *run, const StrokePlace *place, StrokePaint paint, void *context) {
    /* Our own choice, in twips: half a point, a point and a half for bold, and four and a half for thick. */
    enum { THIN_PEN = 10, BOLD_PEN = 30, THICK_PEN = 90, BETWEEN = 20 };
    int number, is_rule = 1;
    for (number = 1; number < run->count; ++number) if (run->letters[number] != run->letters[0]) is_rule = 0;
    for (number = 0; number < run->count; ++number) {
        const int32_t left = run->left + (int32_t)number * run->advance;
        int32_t right = left + run->advance;
        int look, crosses;
        Stroke stroke;
        stroke.ways = ways_of(run->letters[number], &look);
        if (!stroke.ways) continue;
        crosses = (stroke.ways & 3) == 3;
        if (is_rule && crosses) right = run->left + run->width; /* One long line. */
        stroke.paint = paint;
        stroke.context = context;
        stroke.pen = stroke_dots(place, look == STROKE_THICK ? THICK_PEN : run->look.bold ? BOLD_PEN : THIN_PEN);
        if (stroke.pen < 1) stroke.pen = 1;
        stroke.spread = stroke_dots(place, BETWEEN);
        stroke.spread = look == STROKE_DOUBLE ? ((stroke.spread < 1 ? 1 : stroke.spread) + stroke.pen) / 2 : 0;
        stroke.from = place->left + stroke_dots(place, left);
        stroke.to = place->left + stroke_dots(place, right);
        stroke.middle = place->left + stroke_dots(place, (left + right) / 2) - stroke.pen / 2;
        stroke.top = place->top + stroke_dots(place, run->top);
        stroke.bottom = place->top + stroke_dots(place, run->top + PRINT_ROW);
        stroke.center = place->top + stroke_dots(place, run->top + PRINT_ROW / 2) - stroke.pen / 2;
        if (look == STROKE_DOUBLE) { paint_side(&stroke, -1); paint_side(&stroke, 1); }
        else paint_side(&stroke, 0);
        if (is_rule && crosses) break;
    }
}
