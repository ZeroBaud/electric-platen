/* Lines, frames and blocks as rectangles. A frame letter is four arms that meet in the middle of the cell, each of them missing,
 * thin, double or thick. The arms reach the cell's edges, so neighbours join at any size. */
#include "line_shapes.h"

enum { NONE, THIN, DOUBLE, THICK };
/* The arms of a letter: to the left, right, up and down. */
typedef struct { uint16_t letter; uint8_t left, right, up, down; } FrameLetter;
static const FrameLetter frame_letters[] = {
    {0x2500, THIN, THIN, NONE, NONE}, {0x2501, THICK, THICK, NONE, NONE}, {0x2502, NONE, NONE, THIN, THIN}, {0x2503, NONE, NONE, THICK, THICK},
    {0x250C, NONE, THIN, NONE, THIN}, {0x250F, NONE, THICK, NONE, THICK}, {0x2510, THIN, NONE, NONE, THIN}, {0x2513, THICK, NONE, NONE, THICK},
    {0x2514, NONE, THIN, THIN, NONE}, {0x2517, NONE, THICK, THICK, NONE}, {0x2518, THIN, NONE, THIN, NONE}, {0x251B, THICK, NONE, THICK, NONE},
    {0x251C, NONE, THIN, THIN, THIN}, {0x2523, NONE, THICK, THICK, THICK}, {0x2524, THIN, NONE, THIN, THIN}, {0x252B, THICK, NONE, THICK, THICK},
    {0x252C, THIN, THIN, NONE, THIN}, {0x2533, THICK, THICK, NONE, THICK}, {0x2534, THIN, THIN, THIN, NONE}, {0x253B, THICK, THICK, THICK, NONE},
    {0x253C, THIN, THIN, THIN, THIN}, {0x254B, THICK, THICK, THICK, THICK},
    {0x2550, DOUBLE, DOUBLE, NONE, NONE}, {0x2551, NONE, NONE, DOUBLE, DOUBLE},
    {0x2552, NONE, DOUBLE, NONE, THIN}, {0x2553, NONE, THIN, NONE, DOUBLE}, {0x2554, NONE, DOUBLE, NONE, DOUBLE},
    {0x2555, DOUBLE, NONE, NONE, THIN}, {0x2556, THIN, NONE, NONE, DOUBLE}, {0x2557, DOUBLE, NONE, NONE, DOUBLE},
    {0x2558, NONE, DOUBLE, THIN, NONE}, {0x2559, NONE, THIN, DOUBLE, NONE}, {0x255A, NONE, DOUBLE, DOUBLE, NONE},
    {0x255B, DOUBLE, NONE, THIN, NONE}, {0x255C, THIN, NONE, DOUBLE, NONE}, {0x255D, DOUBLE, NONE, DOUBLE, NONE},
    {0x255E, NONE, DOUBLE, THIN, THIN}, {0x255F, NONE, THIN, DOUBLE, DOUBLE}, {0x2560, NONE, DOUBLE, DOUBLE, DOUBLE},
    {0x2561, DOUBLE, NONE, THIN, THIN}, {0x2562, THIN, NONE, DOUBLE, DOUBLE}, {0x2563, DOUBLE, NONE, DOUBLE, DOUBLE},
    {0x2564, DOUBLE, DOUBLE, NONE, THIN}, {0x2565, THIN, THIN, NONE, DOUBLE}, {0x2566, DOUBLE, DOUBLE, NONE, DOUBLE},
    {0x2567, DOUBLE, DOUBLE, THIN, NONE}, {0x2568, THIN, THIN, DOUBLE, NONE}, {0x2569, DOUBLE, DOUBLE, DOUBLE, NONE},
    {0x256A, DOUBLE, DOUBLE, THIN, THIN}, {0x256B, THIN, THIN, DOUBLE, DOUBLE}, {0x256C, DOUBLE, DOUBLE, DOUBLE, DOUBLE}
};

/* The parts found so far. */
typedef struct { ShapePart *parts; int count; } PartList;

/* Adds a rectangle, if it has any dots. */
static void add_part(PartList *list, int left, int top, int right, int bottom) {
    ShapePart *part = &list->parts[list->count];
    if (left >= right || top >= bottom) return;
    part->left = left;
    part->top = top;
    part->right = right;
    part->bottom = bottom;
    ++list->count;
}

/* The same with the two directions exchanged, so that one piece of code serves arms of both. */
static void add_turned(PartList *list, int is_upright, int from, int to, int side, int side_end) {
    if (is_upright) add_part(list, side, from, side_end, to);
    else add_part(list, from, side, to, side_end);
}

/* Where the lines of an arm lie, measured across it: one stretch, or two for a double line. */
typedef struct { int first, first_end, second, second_end; } Strokes;

/* Centers an arm's strokes in the cell. */
static Strokes strokes_of(int kind, int across, int line) {
    Strokes strokes;
    const int width = kind == THICK ? 2 * line + 1 : kind == DOUBLE ? 3 * line : line;
    strokes.first = (across - width) / 2;
    strokes.first_end = strokes.first + (kind == DOUBLE ? line : width);
    strokes.second = strokes.first + (kind == DOUBLE ? 2 * line : 0);
    strokes.second_end = strokes.second + (kind == DOUBLE ? line : 0);
    return strokes;
}

/* How far a stroke must reach to meet the arms that cross it: `near_side` and `far_side` are those on the stroke's own side of
   the middle and on the other. An inner corner of a double line stays open, an outer one is closed. */
static int stroke_end(int near_side, int far_side, int across, int line, int comes_from_start) {
    const int kind = near_side ? near_side : far_side;
    const Strokes crossing = strokes_of(kind ? kind : THIN, across, line);
    const int last = kind == DOUBLE ? crossing.second_end : crossing.first_end;
    if (kind == DOUBLE && near_side) return comes_from_start ? crossing.first_end : crossing.second; /* Turns into the nearer line. */
    return comes_from_start ? last : crossing.first;
}

/* Adds one arm. `before` and `after` are the crossing arms on the side of its first and second stroke. */
static void add_arm(PartList *list, int kind, int is_upright, int is_first_half, int before, int after, int opposite,
                    int along, int across, int line) {
    const Strokes strokes = strokes_of(kind, across, line);
    int stroke;
    if (!kind) return;
    for (stroke = 0; stroke < (kind == DOUBLE ? 2 : 1); ++stroke) {
        const int side = stroke ? strokes.second : strokes.first, side_end = stroke ? strokes.second_end : strokes.first_end;
        const int near_side = kind == DOUBLE ? (stroke ? after : before) : 0;
        int far_side = kind == DOUBLE ? (stroke ? before : after) : (before > after ? before : after);
        int end;
        if (!near_side && opposite == kind) far_side = 0; /* It goes straight on, to the middle and beyond. */
        if (kind != DOUBLE && far_side == DOUBLE && before && after) {
            /* A single line ends at the nearer side of a double one that goes past, unless it crosses that. */
            end = opposite ? along / 2 : stroke_end(DOUBLE, 0, along, line, is_first_half);
        } else if (!near_side && opposite == kind) end = along / 2;
        else end = stroke_end(near_side, far_side, along, line, is_first_half);
        if (is_first_half) add_turned(list, is_upright, 0, end, side, side_end);
        else add_turned(list, is_upright, end, along, side, side_end);
    }
}

/* Blocks and edges of a cell. */
static void add_block(PartList *list, uint32_t letter, int width, int height, int line) {
    if (letter == 0x2580) add_part(list, 0, 0, width, height / 2);                          /* Upper half. */
    if (letter == 0x2581) add_part(list, 0, height - (height + 7) / 8, width, height);      /* Lowest eighth. */
    if (letter == 0x2584) add_part(list, 0, height / 2, width, height);                     /* Lower half. */
    if (letter == 0x2588) add_part(list, 0, 0, width, height);
    if (letter == 0x258C) add_part(list, 0, 0, width / 2, height);                          /* Left half. */
    if (letter == 0x258F) add_part(list, 0, 0, line, height);                               /* Left edge. */
    if (letter == 0x2590) add_part(list, width / 2, 0, width, height);                      /* Right half. */
    if (letter == 0x2594) add_part(list, 0, 0, width, (height + 7) / 8);                    /* Uppermost eighth. */
    if (letter == 0x2595) add_part(list, width - line, 0, width, height);                   /* Right edge. */
}

int line_shape(uint32_t letter, int width, int height, ShapePart parts[MOST_SHAPE_PARTS]) {
    const int line = width < 20 ? 1 : width / 10;
    PartList list;
    unsigned number;
    list.parts = parts;
    list.count = 0;
    if (letter < 0x2500 || letter > 0x259F) return 0;
    if (letter >= 0x2580) { add_block(&list, letter, width, height, line); return list.count; }
    for (number = 0; number < sizeof frame_letters / sizeof *frame_letters; ++number) {
        const FrameLetter *arms = &frame_letters[number];
        if (arms->letter != letter) continue;
        add_arm(&list, arms->left, 0, 1, arms->up, arms->down, arms->right, width, height, line);
        add_arm(&list, arms->right, 0, 0, arms->up, arms->down, arms->left, width, height, line);
        add_arm(&list, arms->up, 1, 1, arms->left, arms->right, arms->down, height, width, line);
        add_arm(&list, arms->down, 1, 0, arms->left, arms->right, arms->up, height, width, line);
        break;
    }
    return list.count;
}

int shade_percent(uint32_t letter) {
    return letter == 0x2591 ? 25 : letter == 0x2592 ? 50 : letter == 0x2593 ? 75 : 0;
}
