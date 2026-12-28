/* TrueType tables and quadratic curves converted from archive/cpp/src/core/letter_shapes.cpp. */
#include "letter_shapes.h"
#include "memory.h"
#include "small_math.h"
#include <fcntl.h>
#include <string.h>
#ifdef __WATCOMC__
#include <io.h>
#else
#include <unistd.h>
#endif
#ifndef O_BINARY
#define O_BINARY 0
#endif

enum { MOST_POINTS = 768, MOST_EDGES = 1024, MOST_INK = 8192, FARTHEST = 32000, NO_EDGE = 0xFFFF, MOST_GLYPH = 16384 };
enum { BLOCK_BYTES = 512, BLOCKS = 4 }; /* Parts of the font's file that stay in memory. */
typedef struct { int across, down; } Dot;
/* A straight line, from its upper to its lower end. Everything is in 64ths of a dot. */
typedef struct { int16_t across, down, low_across, low_down, turn; uint16_t next; } Edge;
typedef struct { int16_t across, up; uint8_t flag; } Point;
/* An edge where it crosses the current scan line, and how to get to the next one without dividing. */
typedef struct {
    int16_t across, turn, left;  /* `left` scan lines are still to come. */
    int16_t step;                /* What `across` changes by, and once more by `extra` whenever `rest` reaches `high`. */
    int16_t extra;
    uint16_t rest, more, high;
} Crossing;
typedef struct { int32_t matrix[4], across, up; int is_plain; } Transform; /* `is_plain`: it changes nothing. */
struct LetterShapes {
    int file;              /* Or -1. */
    uint32_t length, cmap, loca, glyf;
    unsigned units;
    int long_places, failed;
    uint32_t places[BLOCKS];     /* In the file, of each block. */
    unsigned counts[BLOCKS];     /* The bytes in each, 0 if it is empty. */
    int block, oldest;           /* The one used last, and the next to be replaced. */
    uint8_t blocks[BLOCKS][BLOCK_BYTES];
};
/* A letter while its outline is worked out. */
typedef struct {
    LetterShapes *font;
    Edge *edges;         /* The outline as straight lines, */
    size_t room;         /* room for so many, */
    unsigned count;      /* and so many there are. */
    int size, shift;     /* Of the letter, and how far it stands to the right: both in 64ths of a dot. */
    int parts;           /* So many lines stand for a curve. */
    int failed;          /* 1 without memory, or if the font is damaged. */
    int16_t left, right, top, bottom; /* The letter's outermost places. */
} Drawing;

/* Makes the block with a place in the file the current one, and reads it if it isn't in memory. */
static int find_block(LetterShapes *font, uint32_t place) {
    int block, count;
    for (block = 0; block < BLOCKS; ++block)
        if (font->places[block] == place && font->counts[block]) { font->block = block; return 1; }
    block = font->block = font->oldest;
    font->oldest = (block + 1) % BLOCKS;
    font->places[block] = place;
    font->counts[block] = 0;
    if (lseek(font->file, (long)place, SEEK_SET) < 0) return 0;
    count = (int)read(font->file, font->blocks[block], BLOCK_BYTES);
    if (count > 0) font->counts[block] = (unsigned)count;
    return count > 0;
}

/* Read a bounded big-endian number directly from disk. */
static uint32_t font_number(LetterShapes *font, uint32_t place, unsigned bytes) {
    uint32_t value = 0;
    if (place > font->length || bytes > font->length - place) { font->failed = 1; return 0; }
    for (; bytes; --bytes, ++place) {
        const unsigned inside = (unsigned)place & (BLOCK_BYTES - 1);
        const uint32_t start = place - inside;
        if ((font->places[font->block] != start || !font->counts[font->block]) && !find_block(font, start)) { font->failed = 1; return 0; }
        if (inside >= font->counts[font->block]) { font->failed = 1; return 0; }
        value = value << 8 | font->blocks[font->block][inside];
    }
    return value;
}

/* Release a font without retaining any table. */
void letter_shapes_close(LetterShapes *font) {
    if (!font) return;
    if (font->file >= 0) close(font->file);
    memory_free(font);
}

/* Find the needed tables while leaving even cmap and loca on disk. */
LetterShapes *letter_shapes_open(const char *path) {
    LetterShapes *font = memory_resize(NULL, sizeof *font);
    uint32_t entry, head = 0, cmap = 0, count;
    long length;
    if (!font) return NULL;
    memset(font, 0, sizeof *font);
    font->file = open(path, O_RDONLY | O_BINARY);
    if (font->file < 0 || (length = (long)lseek(font->file, 0, SEEK_END)) < 12) goto broken;
    font->length = (uint32_t)length;
    if (font_number(font, 0, 4) != 0x10000UL) goto broken;
    count = font_number(font, 4, 2);
    for (entry = 0; entry < count; ++entry) {
        uint32_t tag = font_number(font, 12 + entry * 16, 4);
        uint32_t place = font_number(font, 20 + entry * 16, 4);
        if (tag == 0x68656164UL) head = place;
        if (tag == 0x636D6170UL) cmap = place;
        if (tag == 0x6C6F6361UL) font->loca = place;
        if (tag == 0x676C7966UL) font->glyf = place;
    }
    if (!head || !cmap || !font->loca || !font->glyf) goto broken;
    font->units = (unsigned)font_number(font, head + 18, 2);
    font->long_places = font_number(font, head + 50, 2) != 0;
    count = font_number(font, cmap + 2, 2);
    for (entry = 0; entry < count; ++entry) {
        uint32_t place = cmap + 4 + entry * 8;
        if (font_number(font, place, 2) == 3 && font_number(font, place + 2, 2) == 1)
            font->cmap = cmap + font_number(font, place + 4, 4);
    }
    if (font->units < 16 || font->units > 8192 || !font->cmap || font_number(font, font->cmap, 2) != 4 || font->failed) goto broken;
    return font;
broken:
    letter_shapes_close(font);
    return NULL;
}

/* Map a Unicode BMP letter using cmap format four. */
static unsigned shape_number(LetterShapes *font, uint32_t letter) {
    uint32_t count = font_number(font, font->cmap + 6, 2) / 2, part;
    uint32_t ends = font->cmap + 14, starts = ends + count * 2 + 2;
    uint32_t steps = starts + count * 2, ranges = steps + count * 2;
    uint32_t behind = count, start, step, range, shape;
    if (letter > 65535UL) return 0;
    for (part = 0; part < behind;) { /* The first part that ends at the letter or behind it. */
        const uint32_t middle = (part + behind) / 2;
        if (font_number(font, ends + middle * 2, 2) < letter) part = middle + 1;
        else behind = middle;
    }
    if (part == count) return 0;
    start = font_number(font, starts + part * 2, 2);
    if (letter < start) return 0;
    step = font_number(font, steps + part * 2, 2);
    range = font_number(font, ranges + part * 2, 2);
    if (!range) return (unsigned)((letter + step) & 65535UL);
    shape = font_number(font, ranges + part * 2 + range + 2 * (letter - start), 2);
    return shape ? (unsigned)((shape + step) & 65535UL) : 0;
}

/* The first scan line at a height or below it. There are eight in a dot, each in the middle of its eighth. */
static int scan_from(int down) { return (down + 3) >> 3; }

/* Keep one straight segment within a fixed working budget, unless no scan line crosses it. */
static void add_edge(Drawing *drawing, Dot from, Dot to) {
    const int is_first = !drawing->count && drawing->left > drawing->right, falls = from.down < to.down;
    Edge *edge;
    if (is_first || from.across < drawing->left) drawing->left = (int16_t)from.across; /* Each end begins the next edge. */
    if (is_first || from.across > drawing->right) drawing->right = (int16_t)from.across;
    if (is_first || from.down < drawing->top) drawing->top = (int16_t)from.down;
    if (is_first || from.down > drawing->bottom) drawing->bottom = (int16_t)from.down;
    if (scan_from(from.down) == scan_from(to.down)) return;
    if (drawing->count == MOST_EDGES || !memory_grow((void **)&drawing->edges, &drawing->room, (size_t)drawing->count + 1, sizeof *drawing->edges)) { drawing->failed = 1; return; }
    edge = &drawing->edges[drawing->count++];
    edge->across = (int16_t)(falls ? from.across : to.across);
    edge->down = (int16_t)(falls ? from.down : to.down);
    edge->low_across = (int16_t)(falls ? to.across : from.across);
    edge->low_down = (int16_t)(falls ? to.down : from.down);
    edge->turn = falls ? 1 : -1;
}

/* Return the midpoint, with the same rounding as the C++ renderer. */
static Dot midpoint(Dot first, Dot second) {
    Dot result;
    result.across = (first.across + second.across) / 2;
    result.down = (first.down + second.down) / 2;
    return result;
}

/* Flatten a quadratic curve into the reference renderer's three to ten segments. */
static void curve_to(Drawing *drawing, Dot from, Dot bend, Dot to, int curved) {
    const int parts = drawing->parts, divisor = parts * parts;
    int part;
    Dot last = from;
    if (!curved) { add_edge(drawing, from, to); return; }
    for (part = 1; part <= parts; ++part) {
        const int rest = parts - part, to_from = rest * rest, middle = 2 * rest * part, to_end = part * part;
        Dot next;
        next.across = quotient_of(product_of(from.across, to_from) + product_of(bend.across, middle) + product_of(to.across, to_end), divisor);
        next.down = quotient_of(product_of(from.down, to_from) + product_of(bend.down, middle) + product_of(to.down, to_end), divisor);
        add_edge(drawing, last, next);
        last = next;
    }
}

/* Transform a font point and scale it to sixty-fourths of a pixel. */
static Dot scaled_point(Drawing *drawing, Point point, const Transform *transform) {
    const int units = (int)drawing->font->units;
    int32_t across = point.across, up = point.up;
    Dot result = {0, 0};
    if (!transform->is_plain) {
        across = (across * transform->matrix[0] + up * transform->matrix[2]) / 16384 + transform->across;
        up = (point.across * transform->matrix[1] + up * transform->matrix[3]) / 16384 + transform->up;
    }
    /* No letter is more than a few times as large as its size. With this limit all places have 16 bits. */
    if (across < -3L * units || across > 3L * units || up < -3L * units || up > 3L * units) { drawing->failed = 1; return result; }
    result.across = quotient_of(product_of((int)across, drawing->size), units) + drawing->shift;
    result.down = -quotient_of(product_of((int)up, drawing->size), units);
    return result;
}

/* Close a contour, inserting the implied points between consecutive bends. */
static void contour(Drawing *drawing, const Point *points, unsigned count, const Transform *transform) {
    unsigned index;
    Dot first = scaled_point(drawing, points[0], transform), last_point = scaled_point(drawing, points[count - 1], transform);
    Dot start = points[0].flag & 1 ? first : points[count - 1].flag & 1 ? last_point : midpoint(first, last_point);
    Dot last = start, bend = start;
    int curved = 0;
    for (index = points[0].flag & 1 ? 1 : 0; index < count; ++index) {
        Dot next = scaled_point(drawing, points[index], transform);
        if (points[index].flag & 1) { curve_to(drawing, last, bend, next, curved); last = next; curved = 0; }
        else {
            if (curved) { Dot middle = midpoint(bend, next); curve_to(drawing, last, bend, middle, 1); last = middle; }
            bend = next; curved = 1;
        }
    }
    curve_to(drawing, last, bend, start, curved);
}

/* Locate one glyph without loading the location table. */
static uint32_t glyph_place(LetterShapes *font, unsigned shape) {
    return font->long_places ? font_number(font, font->loca + (uint32_t)shape * 4, 4) :
        font_number(font, font->loca + (uint32_t)shape * 2, 2) * 2;
}

/* The description of a glyph, read from the file as a whole. */
typedef struct { const uint8_t *next, *end; int is_broken; } Glyph;

/* Goes on reading it. */
static unsigned glyph_byte(Glyph *glyph) {
    if (glyph->next == glyph->end) { glyph->is_broken = 1; return 0; }
    return *glyph->next++;
}
/* The next number of two bytes, the higher one first. */
static int glyph_word(Glyph *glyph) {
    const unsigned high = glyph_byte(glyph);
    return (int16_t)(high << 8 | glyph_byte(glyph));
}

/* Reads how each point is stored. Returns 0 if that is damaged. */
static int read_flags(Glyph *glyph, Point *points, unsigned count) {
    unsigned index = 0;
    while (index < count) {
        const unsigned flag = glyph_byte(glyph);
        unsigned repeats = flag & 8 ? glyph_byte(glyph) : 0;
        if (repeats >= count - index) return 0;
        do points[index++].flag = (uint8_t)flag; while (repeats--);
    }
    return !glyph->is_broken;
}

/* Reads one coordinate of all points: each is stored as the distance from the one before. Returns 0 if that is damaged. */
static int read_places(Glyph *glyph, Point *points, unsigned count, int is_up) {
    const unsigned short_flag = is_up ? 4 : 2, same_flag = is_up ? 32 : 16;
    int value = 0;
    for (; count; --count, ++points) {
        if (points->flag & short_flag) {
            const int step = (int)glyph_byte(glyph);
            value += points->flag & same_flag ? step : -step;
        } else if (!(points->flag & same_flag)) {
            const int step = glyph_word(glyph);
            if (step < -16000 || step > 16000) return 0;
            value += step;
        }
        if (value < -16000 || value > 16000) return 0;
        if (is_up) points->up = (int16_t)value;
        else points->across = (int16_t)value;
    }
    return !glyph->is_broken;
}

/* Turns the curves of a simple glyph into edges. */
static void simple_shape(Drawing *drawing, Glyph *glyph, int curves, const Transform *transform) {
    const uint8_t *ends = glyph->next;
    Point *points;
    unsigned count, first = 0, skipped;
    if (!curves) return;
    if (glyph->end - glyph->next < curves * 2L + 2) { drawing->failed = 1; return; }
    glyph->next += curves * 2;
    count = (unsigned)(glyph->next[-2] << 8 | glyph->next[-1]) + 1;
    skipped = (unsigned)glyph_word(glyph); /* Hints. */
    if (!count || count > MOST_POINTS || (size_t)(glyph->end - glyph->next) < skipped) { drawing->failed = 1; return; }
    glyph->next += skipped;
    points = memory_resize(NULL, (size_t)count * sizeof *points);
    if (!points || !read_flags(glyph, points, count) || !read_places(glyph, points, count, 0) || !read_places(glyph, points, count, 1)) drawing->failed = 1;
    for (; curves && !drawing->failed; --curves, ends += 2) {
        const unsigned end = (unsigned)(ends[0] << 8 | ends[1]);
        if (end < first || end >= count) { drawing->failed = 1; break; }
        contour(drawing, points + first, end - first + 1, transform);
        first = end + 1;
    }
    memory_free(points);
}

static void outline(Drawing *drawing, unsigned shape, const Transform *parent, unsigned depth);

/* Draws the glyphs that another one is made of, for example a letter and its accent. */
static void composite_shape(Drawing *drawing, Glyph *glyph, const Transform *parent, unsigned depth) {
    unsigned flags;
    do {
        Transform child, combined;
        unsigned part, field;
        flags = (unsigned)glyph_word(glyph);
        part = (unsigned)glyph_word(glyph);
        memset(&child, 0, sizeof child);
        child.matrix[0] = child.matrix[3] = 16384;
        child.across = flags & 1 ? glyph_word(glyph) : (int8_t)glyph_byte(glyph);
        child.up = flags & 1 ? glyph_word(glyph) : (int8_t)glyph_byte(glyph);
        if (!(flags & 2)) child.across = child.up = 0;
        if (flags & 8) child.matrix[0] = child.matrix[3] = glyph_word(glyph);
        else if (flags & 64) { child.matrix[0] = glyph_word(glyph); child.matrix[3] = glyph_word(glyph); }
        else if (flags & 128) for (field = 0; field < 4; ++field) child.matrix[field] = glyph_word(glyph);
        if (glyph->is_broken) { drawing->failed = 1; return; }
        for (field = 0; field < 4; ++field)
            combined.matrix[field] = (parent->matrix[field & 1] * child.matrix[field & 2] +
                parent->matrix[(field & 1) + 2] * child.matrix[(field & 2) + 1]) / 16384;
        combined.across = parent->across + (child.across * parent->matrix[0] + child.up * parent->matrix[2]) / 16384;
        combined.up = parent->up + (child.across * parent->matrix[1] + child.up * parent->matrix[3]) / 16384;
        combined.is_plain = combined.matrix[0] == 16384 && combined.matrix[3] == 16384 && !combined.matrix[1] && !combined.matrix[2] &&
            !combined.across && !combined.up;
        outline(drawing, part & 65535u, &combined, depth + 1);
    } while ((flags & 32) && !drawing->failed);
}

/* Reads a glyph and draws it. */
static void outline(Drawing *drawing, unsigned shape, const Transform *parent, unsigned depth) {
    LetterShapes *font = drawing->font;
    const uint32_t from = glyph_place(font, shape), to = glyph_place(font, shape + 1);
    uint8_t *bytes;
    unsigned length;
    Glyph glyph;
    int curves;
    if (to <= from || drawing->failed) return;
    if (to - from < 10 || to - from > MOST_GLYPH) { drawing->failed = 1; return; }
    length = (unsigned)(to - from);
    bytes = memory_resize(NULL, length);
    if (!bytes || lseek(font->file, (long)(font->glyf + from), SEEK_SET) < 0 || (unsigned)read(font->file, bytes, length) != length) drawing->failed = 1;
    else {
        glyph.next = bytes;
        glyph.end = bytes + length;
        glyph.is_broken = 0;
        curves = glyph_word(&glyph);
        glyph.next += 8; /* The size of the letter: it is found out from the edges. */
        if (curves >= 0) simple_shape(drawing, &glyph, curves, parent);
        else if (depth < 5) composite_shape(drawing, &glyph, parent, depth);
    }
    memory_free(bytes);
}

/* Lists the edges by the first scan line that crosses them, so that they needn't be sorted. NULL if memory is short. */
static uint16_t *list_edges(Drawing *drawing, int first_line, unsigned lines) {
    uint16_t *firsts = memory_resize(NULL, (size_t)lines * sizeof *firsts);
    unsigned number;
    if (!firsts) return NULL;
    memset(firsts, 255, (size_t)lines * sizeof *firsts);
    for (number = 0; number < drawing->count; ++number) {
        uint16_t *first = &firsts[scan_from(drawing->edges[number].down) - first_line];
        drawing->edges[number].next = *first;
        *first = (uint16_t)number;
    }
    return firsts;
}

/* Finds where an edge crosses its first scan line. */
static void begin_crossing(Crossing *crossing, const Edge *edge) {
    const int first = scan_from(edge->down);
    const unsigned high = (unsigned)(edge->low_down - edge->down), below = (unsigned)(first * 8 + 4 - edge->down);
    const int is_leftward = edge->low_across < edge->across;
    const unsigned wide = is_leftward ? (unsigned)edge->across - (unsigned)edge->low_across : (unsigned)edge->low_across - (unsigned)edge->across;
    const int moved = (int)part_of_product(wide, below, high);
    crossing->across = (int16_t)(is_leftward ? edge->across - moved : edge->across + moved);
    crossing->turn = edge->turn;
    crossing->left = (int16_t)(scan_from(edge->low_down) - first);
    if (crossing->left == 1) return;
    crossing->rest = (uint16_t)rest_of_product(wide, below, high);
    crossing->high = (uint16_t)high;
    crossing->extra = (int16_t)(is_leftward ? -1 : 1);
    crossing->step = (int16_t)part_of_product(wide, 8, high); /* It fits, as the next scan line crosses the edge too. */
    if (is_leftward) crossing->step = (int16_t)-crossing->step;
    crossing->more = (uint16_t)rest_of_product(wide, 8, high);
}

/* Moves all crossings to the next scan line and drops those of edges that have ended. Returns how many are left. */
static unsigned next_scan(Crossing *cuts, unsigned count) {
    unsigned number, kept = 0;
    for (number = 0; number < count; ++number) {
        Crossing *cut = &cuts[number];
        if (!--cut->left) continue;
        cut->across += cut->step;
        cut->rest += cut->more;
        if (cut->rest >= cut->high) { cut->rest -= cut->high; cut->across += cut->extra; }
        if (kept != number) cuts[kept] = *cut;
        ++kept;
    }
    return kept;
}

/* Puts the crossings in order from the left. They nearly always are already. */
static void sort_crossings(Crossing *cuts, unsigned count) {
    unsigned number, place;
    for (number = 1; number < count; ++number) {
        Crossing moved;
        if (cuts[number].across >= cuts[number - 1].across) continue;
        moved = cuts[number];
        for (place = number; place && cuts[place - 1].across > moved.across; --place) cuts[place] = cuts[place - 1];
        cuts[place] = moved;
    }
}

/* Adds what a scan line covers of each dot between two places. */
static void add_span(uint16_t *sums, unsigned from, unsigned until) {
    uint16_t *sum = sums + (from >> 6), *last = sums + (until >> 6);
    if (sum == last) { *sum += (uint16_t)(until - from); return; }
    *sum++ += (uint16_t)(64 - (from & 63));
    while (sum < last) *sum++ += 64;
    if (until & 63) *last += (uint16_t)(until & 63);
}

/* Release a drawn letter and clear its dimensions. */
void letter_image_free(LetterImage *image) { memory_free(image->ink); memset(image, 0, sizeof *image); }

/* Finds how large a letter is, and gets the memory for its ink. */
static int measure_ink(const Drawing *drawing, LetterImage *image) {
    image->left = drawing->left >> 6;
    image->top = drawing->top >> 6;
    image->width = (drawing->right >> 6) + 1 - image->left;
    image->height = (drawing->bottom >> 6) + 1 - image->top;
    if (image->width > 512 || image->height > 512 || (uint32_t)image->width * (uint32_t)image->height > MOST_INK) return 0;
    image->ink = memory_resize(NULL, (size_t)image->width * (size_t)image->height);
    return image->ink != NULL;
}

/* Fill the winding outline with eight scan lines per dot, retaining only one row of sums and the edges that cross the line. */
static int fill_image(Drawing *drawing, LetterImage *image) {
    Crossing *cuts = NULL;
    uint16_t *sums, *firsts, *next_first;
    uint8_t *ink;
    size_t room = 0;
    unsigned edge, count = 0, cut;
    int row, scan, column, start, result = 0;
    if (drawing->left > drawing->right) return 1;
    if (!measure_ink(drawing, image)) return 0;
    ink = image->ink;
    start = image->left * 64;
    sums = memory_resize(NULL, (size_t)image->width * sizeof *sums);
    firsts = next_first = list_edges(drawing, image->top * 8, (unsigned)image->height * 8);
    if (!sums || !firsts) goto done;
    for (row = 0; row < image->height; ++row) {
        memset(sums, 0, (size_t)image->width * sizeof *sums);
        for (scan = 0; scan < 8; ++scan) {
            int inside = 0;
            for (edge = *next_first++; edge != NO_EDGE; edge = drawing->edges[edge].next) {
                if (!memory_grow((void **)&cuts, &room, (size_t)count + 1, sizeof *cuts)) goto done;
                begin_crossing(&cuts[count++], &drawing->edges[edge]);
            }
            if (!count) continue;
            sort_crossings(cuts, count);
            for (cut = 0; cut + 1 < count; ++cut) {
                inside += cuts[cut].turn;
                if (inside && cuts[cut].across < cuts[cut + 1].across)
                    add_span(sums, (unsigned)(cuts[cut].across - start), (unsigned)(cuts[cut + 1].across - start));
            }
            count = next_scan(cuts, count);
        }
        for (column = 0; column < image->width; ++column) *ink++ = (uint8_t)(sums[column] >= 510 ? 255 : sums[column] / 2);
    }
    result = 1;
done:
    memory_free(cuts);
    memory_free(firsts);
    memory_free(sums);
    return result;
}

/* Draw an empty box for a letter the font hasn't got. */
static void missing_letter(Drawing *drawing, const Transform *identity) {
    const int32_t units = (int32_t)drawing->font->units, high = units * 2 / 3, left = units / 16, right = units / 2, pen = units / 20;
    Point corners[4];
    int number, inside;
    for (inside = 0; inside < 2; ++inside) {
        for (number = 0; number < 4; ++number) {
            const int is_right = inside ? number == 1 || number == 2 : number > 1, is_up = number == 2 || number == (inside ? 3 : 1);
            corners[number].across = (int16_t)(is_right ? right - inside * pen : left + inside * pen);
            corners[number].up = (int16_t)(is_up ? high - inside * pen : inside * pen);
            corners[number].flag = 1;
        }
        contour(drawing, corners, 4, identity);
    }
}

/* Draw a single bounded letter with the same missing-letter box as the C++ version. */
int letter_shapes_draw(LetterShapes *font, uint32_t letter, int32_t size, int shift, LetterImage *image) {
    Drawing drawing;
    static const Transform identity = {{16384, 0, 0, 16384}, 0, 0, 1};
    unsigned shape;
    int result;
    memset(image, 0, sizeof *image); memset(&drawing, 0, sizeof drawing);
    if (!font || size < 1 || size > 8192 || shift < 0 || shift > 63) return 0;
    font->failed = 0;
    drawing.font = font;
    drawing.size = (int)size;
    drawing.shift = shift;
    drawing.left = 1; /* Behind the right side: nothing yet. */
    drawing.parts = (int)(size / 64 / 6);
    if (drawing.parts < 3) drawing.parts = 3;
    if (drawing.parts > 10) drawing.parts = 10;
    shape = shape_number(font, letter);
    if (shape) outline(&drawing, shape, &identity, 0);
    else missing_letter(&drawing, &identity);
    result = !font->failed && !drawing.failed && fill_image(&drawing, image);
    memory_free(drawing.edges);
    if (!result) letter_image_free(image);
    return result;
}
