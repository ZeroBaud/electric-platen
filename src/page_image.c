/* Draws pages in strips of dots, converted from the C++ PageArtist. */
#include "page_image.h"
#include "letter_shapes.h"
#include "picture_image.h"
#include "print_strokes.h"
#include "memory.h"
#include <string.h>

enum { KEPT_LETTERS = 512, /* A document with headings and several fonts needs more than 256. */
       NAME_BYTES = 84, FOLDER_BYTES = 260 };
/* A letter that was drawn before. */
typedef struct {
    LetterImage image;
    uint16_t letter, size;  /* The size and the shift in 64ths of a dot. */
    uint8_t font, shift, is_used;
} KeptLetter;

struct PageImage {
    uint8_t *dots;
    int width, capacity, rows, failed, has_colors, is_quick;
    int32_t row;            /* Of the strip, in the whole picture. */
    int32_t twips_from, twips_until; /* Its place on the page. */
    uint8_t darker[256];    /* What ink makes of a white dot. */
    StrokePlace place;      /* The page's upper left corner and its scale. */
    char folder[FOLDER_BYTES];
    PageImageSources sources;
    PrintOutput output;
    LetterShapes *font;
    int font_kind;
    KeptLetter *letters;    /* By a mixture of what they are; a new one takes the place of an older one. */
    unsigned turn;          /* Which of two places is taken next. */
    unsigned long kept_bytes, most_bytes;
    PictureImage *picture;  /* The one drawn last, still open, and its name. */
    char picture_name[NAME_BYTES];
};

/* Return one of the reference renderer's sixteen grays or 216 RGB colors. */
uint32_t page_color(int number) {
    if (number < 0 || number >= PAGE_COLORS) return 0;
    if (number < 16) return (uint32_t)number * 17 * 0x010101UL;
    number -= 16;
    return (uint32_t)(number / 36 * 51) << 16 | (uint32_t)(number / 6 % 6 * 51) << 8 | (unsigned)(number % 6 * 51);
}

/* Measure squared RGB distance with arithmetic wide enough for DOS. */
static uint32_t color_distance(uint32_t first, uint32_t second) {
    unsigned shift;
    uint32_t sum = 0;
    for (shift = 0; shift <= 16; shift += 8) {
        int32_t difference = (int32_t)(first >> shift & 255) - (int32_t)(second >> shift & 255);
        sum += (uint32_t)(difference * difference);
    }
    return sum;
}

/* Choose between the nearest gray and the nearest six-step RGB color. */
uint8_t nearest_page_color(uint32_t color) {
    unsigned red = (unsigned)(color >> 16 & 255), green = (unsigned)(color >> 8 & 255), blue = (unsigned)(color & 255);
    int gray = (int)(((uint32_t)red + green + blue) / 3 + 8) / 17;
    int colored = 16 + (red + 25) / 51 * 36 + (green + 25) / 51 * 6 + (blue + 25) / 51;
    return (uint8_t)(color_distance(color, page_color(gray)) <= color_distance(color, page_color(colored)) ? gray : colored);
}

/* Twips on the paper to the nearest dot. */
static int32_t dots_at(const PageImage *image, int32_t twips) { return stroke_dots(&image->place, twips); }

/* The same in 64ths of a dot, rounded down. A paper's twips times a screen's dots fit in 32 bits, but not 64 times that. */
static int32_t fine_dots_at(const PageImage *image, int32_t twips) {
    const int32_t product = twips * image->place.width, whole = product / image->place.paper;
    return whole * 64 + (product - whole * image->place.paper) * 64 / image->place.paper;
}

/* Fill only the intersection with the currently allocated strip. */
static void paint(PageImage *image, int32_t left, int32_t top, int32_t right, int32_t bottom, uint8_t color) {
    int32_t row;
    if (left < 0) left = 0;
    if (right > image->width) right = image->width;
    if (top < image->row) top = image->row;
    if (bottom > image->row + image->rows) bottom = image->row + image->rows;
    if (right <= left) return;
    for (row = top; row < bottom; ++row)
        memset(image->dots + (size_t)(row - image->row) * image->width + (size_t)left, color, (size_t)(right - left));
}

/* Shade a rectangle before any letters are drawn. */
static void shade_part(void *context, const PrintShade *shade) {
    PageImage *image = context;
    unsigned percent = shade->percent > 100 ? 100 : shade->percent;
    paint(image, image->place.left + dots_at(image, shade->left), image->place.top + dots_at(image, shade->top),
          image->place.left + dots_at(image, shade->left + shade->width), image->place.top + dots_at(image, shade->top + shade->height),
          (uint8_t)(15 - (15 * percent + 50) / 100));
}

/* Gives back all letters that were kept. */
static void forget_letters(PageImage *image) {
    int number;
    for (number = 0; image->letters && number < KEPT_LETTERS; ++number) {
        letter_image_free(&image->letters[number].image);
        image->letters[number].is_used = 0;
    }
    image->kept_bytes = 0;
}

static PageImage *giving; /* Whose letters and open picture are given back when memory is short. NULL while they are in use. */

/* Gives back the letters and the open picture. */
static void make_room(PageImage *image) {
    forget_letters(image);
    picture_image_close(image->picture);
    image->picture = NULL;
    image->picture_name[0] = 0;
}

int page_image_give_back(void) {
    if (!giving || (!giving->kept_bytes && !giving->picture)) return 0;
    make_room(giving);
    return 1;
}

/* Opens the file of a font, unless it is the one that is open. */
static int select_font(PageImage *image, int kind) {
    static const char *const families[] = {"mono", "sans", "serif"};
    char path[FOLDER_BYTES + 12];
    if (image->font && kind == image->font_kind) return 1;
    letter_shapes_close(image->font);
    strcpy(path, image->folder);
    strcat(path, "/");
    strcat(path, families[kind / 4]);
    strcat(path, "-r.ttf");
    path[strlen(path) - 5] = "rbiz"[kind % 4];
    image->font = letter_shapes_open(path);
    image->font_kind = kind;
    return image->font != NULL;
}

/* 1 if this is the letter that was kept. */
static int is_letter(const KeptLetter *kept, int font, uint16_t letter, uint16_t size, uint8_t shift) {
    return kept->is_used && kept->letter == letter && kept->size == size && kept->font == font && kept->shift == shift;
}

/* Finds a letter's dots, and draws them if they aren't kept. NULL if that fails. Each letter has two places where it can be:
 * so two that would share one don't have to be drawn again and again. */
static const LetterImage *letter_dots(PageImage *image, int font, uint16_t letter, uint16_t size, uint8_t shift) {
    const unsigned place = (letter * 7u + (unsigned)font * 29u + shift + size) % KEPT_LETTERS;
    KeptLetter *kept = &image->letters[place], *other = &image->letters[(place + KEPT_LETTERS / 2) % KEPT_LETTERS];
    if (is_letter(kept, font, letter, size, shift)) return &kept->image;
    if (is_letter(other, font, letter, size, shift)) return &other->image;
    if (kept->is_used && (!other->is_used || (image->turn ^= 1))) kept = other;
    if (kept->is_used) image->kept_bytes -= (unsigned long)kept->image.width * (unsigned)kept->image.height;
    letter_image_free(&kept->image);
    kept->is_used = 0;
    if (image->kept_bytes > image->most_bytes) forget_letters(image);
    giving = NULL; /* The letter being drawn must not be given back. */
    if (!select_font(image, font) || !letter_shapes_draw(image->font, letter, size, shift, &kept->image)) {
        make_room(image); /* Perhaps that is enough. */
        if (!select_font(image, font) || !letter_shapes_draw(image->font, letter, size, shift, &kept->image)) { image->failed = 1; giving = image; return NULL; }
    }
    giving = image;
    kept->letter = letter;
    kept->size = size;
    kept->font = (uint8_t)font;
    kept->shift = shift;
    kept->is_used = 1;
    image->kept_bytes += (unsigned long)kept->image.width * (unsigned)kept->image.height;
    return &kept->image;
}

/* Adds a letter's ink to the dots of this strip. `across` is in 64ths of a dot. */
static void add_letter(PageImage *image, int font, uint16_t letter, int32_t size, int32_t across, int32_t baseline) {
    const LetterImage *drawn = letter_dots(image, font, letter, (uint16_t)size, (uint8_t)(image->is_quick ? 0 : (across & 63) / 16 * 16));
    int32_t left, top;
    int down, column, from, until, first, behind;
    const uint8_t *ink;
    uint8_t *dot;
    if (!drawn || !drawn->ink) return;
    left = (across >> 6) + drawn->left;
    top = baseline + drawn->top;
    from = image->row > top ? (int)(image->row - top) : 0;
    until = top + drawn->height > image->row + image->rows ? (int)(image->row + image->rows - top) : drawn->height;
    first = left < 0 ? (int)-left : 0;
    behind = left + drawn->width > image->width ? (int)(image->width - left) : drawn->width;
    if (from >= until || first >= behind) return;
    ink = drawn->ink + (unsigned)from * (unsigned)drawn->width + (unsigned)first;
    dot = image->dots + (size_t)(top + from - image->row) * (size_t)image->width + (size_t)(left + first);
    for (down = from; down < until; ++down) {
        for (column = behind - first; column; --column, ++ink, ++dot) {
            if (!*ink) continue;
            if (*dot == PAGE_WHITE) *dot = image->darker[*ink];
            else if (*dot < PAGE_GRAYS) *dot = (uint8_t)(*dot - (*dot * (unsigned)*ink + 127) / 255);
        }
        ink += drawn->width - (behind - first);
        dot += image->width - (behind - first);
    }
}

/* Draws a part of a frame. */
static void paint_stroke(void *context, int32_t left, int32_t top, int32_t right, int32_t bottom) { paint(context, left, top, right, bottom, PAGE_BLACK); }

/* Draws the lines under and through some letters. */
static void paint_lines(PageImage *image, const PrintRun *run, int32_t size, int32_t baseline) {
    const int32_t left = image->place.left + dots_at(image, run->left), right = image->place.left + dots_at(image, run->left + run->width);
    int32_t thick = dots_at(image, size / (run->look.bold ? 11 : 16)), below = dots_at(image, size / 10), above = dots_at(image, size / 4);
    if (thick < 1) thick = 1;
    if (below < 1) below = 1;
    if (run->look.underlines) paint(image, left, baseline + below, right, baseline + below + thick, PAGE_BLACK);
    if (run->look.underlines > 1) paint(image, left, baseline + below + 2 * thick, right, baseline + below + 3 * thick, PAGE_BLACK);
    if (run->look.strike) paint(image, left, baseline - above, right, baseline - above + thick, PAGE_BLACK);
}

/* Draws some letters, unless they are outside the strip. */
static void run_part(void *context, const PrintRun *run) {
    enum { BASELINE = 185 }; /* Twips below the top of a line. */
    PageImage *image = context;
    const int half_points = run->advance ? 24 : /* Where all letters are equally wide, they are equally high too. */
        image->sources.letter_size ? image->sources.letter_size(image->sources.context, &run->look) : run->look.half_points;
    const int32_t size = half_points * 10L, reach = size + (run->look.baseline < 0 ? -run->look.baseline : run->look.baseline) * 10L + PRINT_ROW;
    int32_t baseline, across = run->left, dots_size;
    int number, font;
    if (run->count <= 0 || image->failed) return;
    if (run->top + PRINT_ROW + reach < image->twips_from || run->top - reach > image->twips_until) return;
    if (is_stroke(run->letters[0])) { strokes_paint(run, &image->place, paint_stroke, image); return; }
    font = (run->advance || !image->sources.shape ? 0 : image->sources.shape(image->sources.context, run->look.font)) * 4 + run->look.bold + run->look.italic * 2;
    baseline = image->place.top + dots_at(image, run->top + BASELINE - run->look.baseline * 10L);
    dots_size = fine_dots_at(image, size);
    for (number = 0; number < run->count; ++number) {
        const uint16_t letter = run->letters[number];
        if (letter != ' ') add_letter(image, font, letter, dots_size,
            image->place.left * 64 + fine_dots_at(image, across), baseline);
        across += run->advance ? run->advance : image->sources.letter_width ?
            image->sources.letter_width(image->sources.context, &run->look, letter) : PRINT_CELL;
    }
    paint_lines(image, run, size, baseline);
}

/* ---- Pictures ---- */

/* Opens a linked picture, unless it is the one that is open. NULL if it can't be shown. */
static PictureImage *open_picture(PageImage *image, const char *name) {
    const char *path;
    if (!strcmp(name, image->picture_name)) return image->picture;
    picture_image_close(image->picture);
    image->picture = NULL;
    if (strlen(name) >= NAME_BYTES) return NULL;
    strcpy(image->picture_name, name);
    path = image->sources.picture_path ? image->sources.picture_path(image->sources.context, name) : name;
    if (path) image->picture = picture_image_open(path);
    return image->picture;
}

/* The part of a picture's rows or columns that a dot stands for, at least one. */
static void part_of(int32_t dot, int32_t dots, int size, int *from, int *until) {
    *from = (int)(dot * size / dots); /* At most 8000 each: see picture_image.c. */
    *until = (int)((dot + 1) * size / dots);
    if (*until <= *from) *until = *from + 1;
    if (*until > size) *until = size;
}

/* Draws a row of dots of a picture: each has the color of one point of the part it stands for. */
static int quick_picture_row(PageImage *image, PictureImage *picture, int32_t row, int32_t left, int32_t width, int from) {
    const unsigned across = (unsigned)picture_image_width(picture), dots = (unsigned)width, step = across / dots, more = across % dots;
    const uint32_t *colors = picture_image_row(picture, from);
    uint8_t *dot = image->dots + (size_t)(row - image->row) * (size_t)image->width + (size_t)(left < 0 ? 0 : left);
    uint32_t before = 0;
    uint8_t color = PAGE_BLACK;
    unsigned column, rest = 0;
    if (!colors) return 0;
    for (column = 0; column < dots; ++column) {
        if (*colors != before) {
            before = *colors;
            color = nearest_page_color(before);
            if (color >= PAGE_GRAYS) image->has_colors = 1;
        }
        if (left + (int32_t)column >= 0 && left + (int32_t)column < image->width) *dot++ = color;
        colors += step;
        rest += more;
        if (rest >= dots) { rest -= dots; ++colors; }
    }
    return 1;
}

/* Draws a row of dots of a picture: each has the average color of the part it stands for. Returns 0 if the file is damaged. */
static int picture_row(PageImage *image, PictureImage *picture, int32_t row, int32_t left, int32_t width, int from, int until, uint32_t *sums) {
    const int across = picture_image_width(picture);
    int32_t column;
    int source_row, source_from, source_until, part;
    memset(sums, 0, (size_t)width * 3 * sizeof *sums);
    for (source_row = from; source_row < until; ++source_row) {
        const uint32_t *colors = picture_image_row(picture, source_row);
        uint32_t *sum = sums;
        if (!colors) return 0;
        for (column = 0; column < width; ++column, sum += 3) {
            part_of(column, width, across, &source_from, &source_until);
            for (part = source_from; part < source_until; ++part) {
                sum[0] += colors[part] >> 16 & 255;
                sum[1] += colors[part] >> 8 & 255;
                sum[2] += colors[part] & 255;
            }
        }
    }
    for (column = 0; column < width; ++column, sums += 3) {
        uint32_t count;
        uint8_t color;
        if (left + column < 0 || left + column >= image->width) continue;
        part_of(column, width, across, &source_from, &source_until);
        count = (uint32_t)(source_until - source_from) * (uint32_t)(until - from);
        color = nearest_page_color(sums[0] / count << 16 | sums[1] / count << 8 | sums[2] / count);
        if (color >= PAGE_GRAYS) image->has_colors = 1;
        image->dots[(size_t)(row - image->row) * (size_t)image->width + (size_t)(left + column)] = color;
    }
    return 1;
}

/* Draws the part of a line of a picture that is in the strip. */
static void draw_picture(PageImage *image, const PrintPicture *slice) {
    PictureImage *picture;
    const int32_t start = slice->top - (int32_t)slice->part * PRINT_ROW;
    const int32_t left = image->place.left + dots_at(image, slice->left), width = image->place.left + dots_at(image, slice->left + slice->width) - left;
    const int32_t top = image->place.top + dots_at(image, start);
    const int32_t height = image->place.top + dots_at(image, start + (int32_t)slice->parts * PRINT_ROW) - top;
    int32_t row = image->place.top + dots_at(image, slice->top), bottom = image->place.top + dots_at(image, slice->top + PRINT_ROW);
    uint32_t *sums;
    int from, until;
    if (row < image->row) row = image->row;
    if (bottom > image->row + image->rows) bottom = image->row + image->rows;
    if (row >= bottom || width <= 0 || height <= 0 || (picture = open_picture(image, slice->name)) == NULL) return;
    sums = memory_resize(NULL, (size_t)width * 3 * sizeof *sums);
    if (!sums) { forget_letters(image); sums = memory_resize(NULL, (size_t)width * 3 * sizeof *sums); }
    if (!sums) { image->failed = 1; return; }
    for (; row < bottom; ++row) {
        part_of(row - top, height, picture_image_height(picture), &from, &until);
        if (image->is_quick ? !quick_picture_row(image, picture, row, left, width, from) : !picture_row(image, picture, row, left, width, from, until, sums)) break;
    }
    memory_free(sums);
}

/* The same, while the picture that is drawn must not be given back. */
static void picture_part(void *context, const PrintPicture *slice) {
    giving = NULL;
    draw_picture(context, slice);
    giving = context;
}

/* ---- Strips ---- */

PageImage *page_image_open(int width, unsigned budget, unsigned long kept_bytes, const char *folder, const PageImageSources *sources) {
    PageImage *image;
    unsigned rows;
    if (width < 1 || strlen(folder) >= FOLDER_BYTES) return NULL;
    rows = budget / (unsigned)width;
    image = memory_resize(NULL, sizeof *image);
    if (!image) return NULL;
    memset(image, 0, sizeof *image);
    image->width = width;
    image->letters = memory_resize(NULL, KEPT_LETTERS * sizeof *image->letters);
    if (image->letters) memset(image->letters, 0, KEPT_LETTERS * sizeof *image->letters);
    while (image->letters && rows && !(image->dots = memory_resize(NULL, (size_t)rows * (size_t)width))) rows /= 2;
    if (!image->dots) { page_image_close(image); return NULL; }
    image->capacity = (int)rows;
    image->most_bytes = kept_bytes;
    strcpy(image->folder, folder);
    if (sources) image->sources = *sources;
    image->output.context = image;
    image->output.run = run_part;
    image->output.shade = shade_part;
    image->output.picture = picture_part;
    for (rows = 0; rows < 256; ++rows) image->darker[rows] = (uint8_t)(PAGE_WHITE - (PAGE_WHITE * rows + 127) / 255);
    if (!select_font(image, 0)) { page_image_close(image); return NULL; }
    giving = image;
    memory_short = page_image_give_back;
    return image;
}

void page_image_close(PageImage *image) {
    if (!image) return;
    memory_short = NULL;
    giving = NULL;
    forget_letters(image);
    letter_shapes_close(image->font);
    picture_image_close(image->picture);
    memory_free(image->letters);
    memory_free(image->dots);
    memory_free(image);
}

/* Return the strip capacity for planning print_page calls. */
int page_image_rows(const PageImage *image) { return image->capacity; }
/* Return the last strip's palette indices. */
const uint8_t *page_image_dots(const PageImage *image) { return image->dots; }
uint8_t *page_image_room(PageImage *image) { return image->dots; }
void page_image_quick(PageImage *image) { image->is_quick = 1; }
int page_image_has_colors(const PageImage *image) { return image->has_colors; }
/* Report a letter or font failure to the caller. */
int page_image_failed(const PageImage *image) { return image->failed; }

/* Begins a strip in the color of the desk. */
void page_image_strip(PageImage *image, int32_t row, int rows) {
    image->row = row;
    image->rows = rows;
    memset(image->dots, PAGE_BLACK, (size_t)rows * (size_t)image->width);
}

const PrintOutput *page_image_page(PageImage *image, int32_t left, int32_t top, int width, int32_t paper_width, int32_t paper_height) {
    enum { LARGEST = 1500 };  /* Twips that a letter reaches above or below its line. */
    image->place.left = left;
    image->place.top = top;
    image->place.width = width;
    image->place.paper = paper_width;
    image->twips_from = (image->row - top - 1) * paper_width / width;
    image->twips_until = (image->row + image->rows - top + 1) * paper_width / width + 1;
    image->output.from = image->twips_from - LARGEST; /* Nothing behind that reaches into the strip. */
    if (image->output.from < 0) image->output.from = 0;
    image->output.until = image->twips_until + LARGEST;
    if (image->output.until < 1) image->output.until = 1;
    paint(image, left, top, left + width, top + dots_at(image, paper_height), PAGE_WHITE);
    return &image->output;
}

void page_image_bar(PageImage *image, int32_t top, int32_t bottom, uint8_t color) { paint(image, 0, top, image->width, bottom, color); }

/* Writes a text in letters of the same width: six tenths of their size. */
void page_image_write(PageImage *image, const char *text, int left, int32_t baseline, int size, int is_bold) {
    int32_t across = left * 64L;
    if (baseline + size < image->row || baseline - size > image->row + image->rows) return;
    for (; *text; ++text) {
        if (*text != ' ') add_letter(image, is_bold ? 1 : 0, (uint8_t)*text, size * 64L, (across + 32) / 64 * 64, baseline); /* At whole dots: fewer different letters. */
        across += size * 64L * 3 / 5;
    }
}
