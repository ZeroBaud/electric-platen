/* Writes a PDF file. The format: PDF Reference, third edition (version 1.4), Adobe 2001: 3.4 file structure, 4 graphics, 5 text,
 * D.1 the letters' codes. The page's own unit is the twip, 1440 to an inch, so that all places are whole numbers. */
#include "pdf_file.h"
#include "memory.h"
#include "output_file.h"
#include "page_list.h"
#include "picture_image.h"
#include "print_strokes.h"
#include "printer.h"
#include "files.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#ifdef __WATCOMC__
#include <io.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#endif
#ifndef O_BINARY
#define O_BINARY 0
#endif

enum { BUFFER_SIZE = 1024, NAME_ROOM = 82, PATH_SIZE = 260 };
enum { FAMILIES = 3, SYMBOL_FONT = 12, FONTS };   /* Four looks of each family, and Symbol. */
enum { CATALOG = 1, PAGE_LIST, RESOURCES, INFORMATION, FIRST_PAGE_OBJECT }; /* The numbers of the file's first objects. */
enum { OBJECTS_FOR_PAGE = 3 };                    /* The page, what is on it, and how long that is. */
enum { BASELINE = 185 };                          /* Twips below the top of a line, as in the preview. */
enum { MOST_COLORS = 256 };

typedef struct { char name[NAME_ROOM]; } PictureName;

/* A picture on the page: the rows of its box come one by one. */
typedef struct {
    int number;                    /* In the list of names from 1, or 0. */
    int32_t left, top, width, height; /* All of it, */
    int32_t from, until;           /* and the part on this page. */
} ShownPicture;

typedef struct {
    int file;
    uint8_t buffer[BUFFER_SIZE];
    unsigned length;
    uint32_t written;              /* Bytes before those in the buffer. */
    int has_failed, is_short_of_memory;
    uint32_t *places;              /* Where each object starts, from number 1 on. */
    size_t object_count, place_room;
    PrintPages *pages;
    int32_t page_height;
    /* What the page's text is set to. */
    int is_text, font, size;
    int32_t across, down;          /* The place the next letters are counted from. */
    uint16_t used_fonts;           /* A bit for each. */
    PictureName *pictures;
    size_t picture_count, picture_room;
    ShownPicture shown;
    uint32_t colors[MOST_COLORS];  /* Of the picture being written. */
    int color_count, color_found;
    uint8_t packed[128];           /* Different bytes that wait to be written together. */
    int packed_count, repeated;    /* How often the last byte came. */
    char path[PATH_SIZE];
} Pdf;

/* ---- Bytes ---- */

/* Writes the buffer to the disk. */
static void empty_buffer(Pdf *pdf) {
    if (pdf->length && !pdf->has_failed && write(pdf->file, pdf->buffer, pdf->length) != (int)pdf->length) pdf->has_failed = 1;
    pdf->written += pdf->length;
    pdf->length = 0;
}

/* Writes a byte. */
static void put_byte(Pdf *pdf, int byte) {
    if (pdf->length == BUFFER_SIZE) empty_buffer(pdf);
    pdf->buffer[pdf->length++] = (uint8_t)byte;
}

/* Writes a text. */
static void put_text(Pdf *pdf, const char *text) { while (*text) put_byte(pdf, *text++); }

/* Writes a number in at least some digits. */
static void put_digits(Pdf *pdf, uint32_t number, int least) {
    char digits[12];
    int count = 0;
    do { digits[count++] = (char)('0' + number % 10); number /= 10; } while (number || count < least);
    while (count) put_byte(pdf, digits[--count]);
}

/* Writes a number and a space. */
static void put_number(Pdf *pdf, int32_t number) {
    if (number < 0) put_byte(pdf, '-');
    put_digits(pdf, (uint32_t)(number < 0 ? -number : number), 1);
    put_byte(pdf, ' ');
}

/* Writes a number of hundredths and a space. */
static void put_hundredths(Pdf *pdf, int32_t number) {
    put_digits(pdf, (uint32_t)(number / 100), 1);
    put_byte(pdf, '.');
    put_digits(pdf, (uint32_t)(number % 100), 2);
    put_byte(pdf, ' ');
}

/* Writes a letter inside parentheses. */
static void put_in_string(Pdf *pdf, int letter) {
    if (letter == '(' || letter == ')' || letter == '\\') put_byte(pdf, '\\');
    put_byte(pdf, letter);
}

/* ---- Objects ---- */

/* How many bytes of the file come before the next one. */
static uint32_t place_now(const Pdf *pdf) { return pdf->written + pdf->length; }

/* Begins an object: whatever other objects refer to by its number. */
static void begin_object(Pdf *pdf, uint32_t number) {
    if (number > pdf->object_count) {
        if (!memory_grow((void **)&pdf->places, &pdf->place_room, (size_t)number, sizeof *pdf->places)) { pdf->is_short_of_memory = 1; return; }
        memset(pdf->places + pdf->object_count, 0, ((size_t)number - pdf->object_count) * sizeof *pdf->places);
        pdf->object_count = (size_t)number;
    }
    pdf->places[(size_t)number - 1] = place_now(pdf);
    put_number(pdf, (int32_t)number);
    put_text(pdf, "0 obj\n");
}
/* Ends the object that was begun last. */
static void end_object(Pdf *pdf) { put_text(pdf, "\nendobj\n"); }

/* Refers to an object. */
static void put_reference(Pdf *pdf, uint32_t number) { put_number(pdf, (int32_t)number); put_text(pdf, "0 R "); }

/* Writes how long some data was, as an object, since that isn't known when the data begins. */
static void put_length(Pdf *pdf, uint32_t number, uint32_t length) {
    begin_object(pdf, number);
    put_number(pdf, (int32_t)length);
    end_object(pdf);
}

/* ---- Lines and areas ---- */

/* Letters and areas can't be mixed: ends the letters. */
static void end_text(Pdf *pdf) {
    if (pdf->is_text) put_text(pdf, "ET\n");
    pdf->is_text = 0;
}

/* Fills an area in the color that is set. Heights are counted from the paper's lower edge in a PDF file. */
static void put_area(void *context, int32_t left, int32_t top, int32_t right, int32_t bottom) {
    Pdf *pdf = context;
    if (right <= left || bottom <= top) return;
    end_text(pdf);
    put_number(pdf, left);
    put_number(pdf, pdf->page_height - bottom);
    put_number(pdf, right - left);
    put_number(pdf, bottom - top);
    put_text(pdf, "re f\n");
}

/* Sets the gray for areas: how much of 100 is black. */
static void put_gray(Pdf *pdf, unsigned percent) {
    end_text(pdf);
    put_hundredths(pdf, 100 - (int32_t)(percent > 100 ? 100 : percent));
    put_text(pdf, "g\n");
}

/* Draws a gray area behind the letters. */
static void put_shade(void *context, const PrintShade *shade) {
    put_gray(context, shade->percent);
    put_area(context, shade->left, shade->top, shade->left + shade->width, shade->top + shade->height);
    put_gray(context, 100);
}

/* ---- Letters ---- */

/* The byte for a letter in the usual fonts, or 0 if they haven't got it. PDF Reference, D.1, WinAnsiEncoding: Unicode's own numbers
   from 160 to 255. A letter without a byte there, the dotless i, takes the free 129: see put_fonts(). */
static int usual_byte(uint16_t letter) {
    enum { FLORIN = 131, DOTLESS_I = 129, MIDDLE_DOT = 183 };
    if ((letter >= ' ' && letter < 127) || (letter >= 160 && letter < 256)) return letter;
    return letter == 0x0192 ? FLORIN : letter == 0x0131 ? DOTLESS_I : letter == 0x2219 ? MIDDLE_DOT : 0;
}

/* The byte for a letter in the font Symbol, or 0. Adobe's metrics for that font list the codes. */
static int symbol_byte(uint16_t letter) {
    static const struct { uint16_t letter; uint8_t byte; } symbols[] = {
        {0x03B1, 97}, {0x0393, 71}, {0x03C0, 112}, {0x03A3, 83}, {0x03C3, 115}, {0x03C4, 116}, {0x03A6, 70}, {0x0398, 81}, {0x03A9, 87},
        {0x03B4, 100}, {0x221E, 165}, {0x03C6, 102}, {0x03B5, 101}, {0x2229, 199}, {0x2261, 186}, {0x2265, 179}, {0x2264, 163},
        {0x2320, 243}, {0x2321, 245}, {0x2248, 187}, {0x221A, 214}
    };
    unsigned number;
    for (number = 0; number < sizeof symbols / sizeof *symbols; ++number) if (symbols[number].letter == letter) return symbols[number].byte;
    return 0;
}

/* Begins letters of a font and size at a place: that of their feet. */
static void begin_text(Pdf *pdf, int font, int size, int32_t across, int32_t down) {
    if (!pdf->is_text) {
        put_text(pdf, "BT\n");
        pdf->is_text = 1;
        pdf->across = pdf->down = 0;
    }
    if (font != pdf->font || size != pdf->size) {
        put_text(pdf, "/F");
        put_number(pdf, font);
        put_number(pdf, size);
        put_text(pdf, "Tf ");
        pdf->font = font;
        pdf->size = size;
        pdf->used_fonts |= (uint16_t)(1u << font);
    }
    down = pdf->page_height - down;
    put_number(pdf, across - pdf->across);
    put_number(pdf, down - pdf->down);
    put_text(pdf, "Td (");
    pdf->across = across;
    pdf->down = down;
}
/* Ends a line of text that begin_text() began. */
static void finish_text(Pdf *pdf) { put_text(pdf, ")Tj\n"); }

/* The number of a font in the file: its family, and in it the regular, bold, italic and bold italic one. */
static int font_of(const PrintRun *run) { return (run->advance ? 0 : printer_font_shape(run->look.font)) * 4 + run->look.bold + run->look.italic * 2; }

/* The width of a run's letter. */
static int width_of(const PrintRun *run, int number) {
    return run->advance ? run->advance :
        printer_letter_width(run->look.font, run->look.bold, run->look.italic, run->look.half_points, run->letters[number]);
}

/* Draws a letter that no font has, as areas: DOS's blocks and shades, and boxes of single and double lines mixed. */
static void put_drawn_letter(Pdf *pdf, uint16_t letter, int32_t left, int32_t top, int32_t width) {
    /* The ways of the letters from 0x2552 on that aren't in print_strokes.c, two bits each for left, right, up and down: 1 for a
       single and 2 for a double line. They are as Unicode names them. */
    static const uint8_t mixed[] = {
        0x00, 0x00, 0x21, 0x12, 0x00, 0x81, 0x42, 0x00, 0x24, 0x18, 0x00, 0x84, 0x48, 0x00, 0x25, 0x1A, 0x00, 0x85, 0x4A, 0x00,
        0x00, 0x52, 0xA2, 0x00, 0x58, 0xA8, 0x00, 0x5A, 0xAA};
    const int32_t right = left + width, bottom = top + PRINT_ROW, middle = left + width / 2, center = top + PRINT_ROW / 2;
    if (letter >= 0x2591 && letter <= 0x2593) {
        put_gray(pdf, (letter - 0x2590u) * 25u);
        put_area(pdf, left, top, right, bottom);
        put_gray(pdf, 100);
    } else if (letter == 0x2580) put_area(pdf, left, top, right, center);
    else if (letter == 0x2584) put_area(pdf, left, center, right, bottom);
    else if (letter == 0x2588) put_area(pdf, left, top, right, bottom);
    else if (letter == 0x258C) put_area(pdf, left, top, middle, bottom);
    else if (letter == 0x2590) put_area(pdf, middle, top, right, bottom);
    else if (letter == 0x25A0) put_area(pdf, left + width / 5, center - width * 3 / 10, right - width / 5, center + width * 3 / 10);
    else if (letter == 0x2017) { put_area(pdf, left, top + 205, right, top + 215); put_area(pdf, left, top + 225, right, top + 235); }
    else if (letter == 0x2310) { put_area(pdf, left + 20, center, right - 20, center + 12); put_area(pdf, left + 20, center, left + 32, center + 40); }
    else if (letter >= 0x2552 && letter < 0x2552 + sizeof mixed - 2) {
        const unsigned ways = mixed[letter - 0x2550];
        const int sideways = (ways >> 6 | (ways >> 4 & 3)) & 2 ? 15 : 0, upright = (ways >> 2 | ways) & 2 ? 15 : 0;
        int side;
        for (side = -1; side <= 1; side += 2) { /* Single lines are drawn twice in the same place. */
            const int32_t row = center + side * sideways, column = middle + side * upright;
            put_area(pdf, ways >> 6 ? left : middle - upright - 5, row - 5, ways >> 4 & 3 ? right : middle + upright + 5, row + 5);
            put_area(pdf, column - 5, ways >> 2 & 3 ? top : center - sideways - 5, column + 5, ways & 3 ? bottom : center + sideways + 5);
        }
    }
}

/* Writes a letter that the usual fonts haven't got. */
static void put_odd_letter(Pdf *pdf, const PrintRun *run, uint16_t letter, int32_t left, int32_t foot, int width) {
    const int size = run->look.half_points * 10, symbol = symbol_byte(letter);
    if (symbol) {
        begin_text(pdf, SYMBOL_FONT, size, left, foot);
        put_in_string(pdf, symbol);
        finish_text(pdf);
    } else if (letter == 0x207F) { /* A small raised n. */
        begin_text(pdf, font_of(run), size * 3 / 5, left, foot - size * 3 / 10);
        put_text(pdf, "n)Tj\n");
    } else if (letter == 0x20A7) { /* The sign for pesetas: its two letters, made narrow. */
        begin_text(pdf, font_of(run), size * 3 / 5, left, foot);
        put_text(pdf, "Pt)Tj\n");
    } else if (is_stroke(letter)) {
        const StrokePlace whole = {0, 0, 1, 1};
        PrintRun one = *run;
        one.left = left;
        one.width = one.advance = width;
        one.letters = &letter;
        one.count = 1;
        strokes_paint(&one, &whole, put_area, pdf);
    } else put_drawn_letter(pdf, letter, left, run->top, width);
}

/* Draws the lines under and through some letters, in proportion to them. */
static void put_lines(Pdf *pdf, const PrintRun *run, int32_t foot) {
    const int32_t size = run->look.half_points * 10L, thick = size / (run->look.bold ? 11 : 16) > 1 ? size / (run->look.bold ? 11 : 16) : 1;
    const int32_t right = run->left + run->width, under = foot + (size / 10 > 1 ? size / 10 : 1), through = foot - size / 4;
    if (run->look.underlines) put_area(pdf, run->left, under, right, under + thick);
    if (run->look.underlines > 1) put_area(pdf, run->left, under + 2 * thick, right, under + 3 * thick);
    if (run->look.strike) put_area(pdf, run->left, through, right, through + thick);
}

/* Where a letter of a run begins, counted on from the last one that was asked for: looking up widths takes time, and most aren't needed. */
static int32_t place_in_run(const PrintRun *run, int number, int32_t *left, int *counted) {
    for (; *counted < number; ++*counted) *left += width_of(run, *counted);
    return *left;
}

/* Writes the letters of a run. */
static void put_run(void *context, const PrintRun *run) {
    Pdf *pdf = context;
    const int32_t foot = run->top + BASELINE - run->look.baseline * 10;
    int32_t left = run->left;
    int number, counted = 0, is_open = 0;
    if (run->advance && run->count && is_stroke(run->letters[0])) {
        const StrokePlace whole = {0, 0, 1, 1};
        strokes_paint(run, &whole, put_area, pdf);
        return;
    }
    for (number = 0; number < run->count; ++number) {
        const uint16_t letter = run->letters[number];
        const int byte = usual_byte(letter);
        if (byte) {
            if (!is_open && letter != ' ') { begin_text(pdf, font_of(run), run->look.half_points * 10, place_in_run(run, number, &left, &counted), foot); is_open = 1; }
            if (is_open) put_in_string(pdf, byte);
        } else {
            if (is_open) finish_text(pdf);
            is_open = 0;
            place_in_run(run, number, &left, &counted);
            put_odd_letter(pdf, run, letter, left, foot, width_of(run, number));
        }
    }
    if (is_open) finish_text(pdf);
    put_lines(pdf, run, foot);
}

/* ---- Pictures ---- */

/* The number of a linked picture from 1 on, or 0 if it can't be shown. */
static int picture_number(Pdf *pdf, const char *name, const PdfWishes *wishes) {
    PictureImage *image;
    size_t number;
    for (number = 0; number < pdf->picture_count; ++number) if (!strcmp(pdf->pictures[number].name, name)) return (int)number + 1;
    if (!wishes->find_picture || strlen(name) >= NAME_ROOM || !wishes->find_picture(wishes->context, name, pdf->path, PATH_SIZE)) return 0;
    image = picture_image_open(pdf->path);
    if (!image) return 0;
    picture_image_close(image);
    if (!memory_grow((void **)&pdf->pictures, &pdf->picture_room, pdf->picture_count + 1, sizeof *pdf->pictures)) { pdf->is_short_of_memory = 1; return 0; }
    strcpy(pdf->pictures[pdf->picture_count++].name, name);
    return (int)pdf->picture_count;
}

/* Shows the picture whose rows have come, over its box. Only the part on this page is let through. */
static void show_picture(Pdf *pdf) {
    ShownPicture *shown = &pdf->shown;
    if (shown->number) {
        end_text(pdf);
        put_text(pdf, "q ");
        put_number(pdf, shown->left);
        put_number(pdf, pdf->page_height - shown->until);
        put_number(pdf, shown->width);
        put_number(pdf, shown->until - shown->from);
        put_text(pdf, "re W n ");
        put_number(pdf, shown->width);
        put_text(pdf, "0 0 ");
        put_number(pdf, shown->height);
        put_number(pdf, shown->left);
        put_number(pdf, pdf->page_height - shown->top - shown->height);
        put_text(pdf, "cm /P");
        put_number(pdf, shown->number);
        put_text(pdf, "Do Q\n");
    }
    shown->number = 0;
}

typedef struct { Pdf *pdf; const PdfWishes *wishes; } PageContext; /* What a page's letters, areas and pictures are handed. */

/* Takes a row of a picture's box. */
static void take_picture(void *context, const PrintPicture *picture) {
    PageContext *page = context;
    Pdf *pdf = page->pdf;
    ShownPicture *shown = &pdf->shown;
    const int32_t top = picture->top - (int32_t)picture->part * PRINT_ROW;
    const int number = picture_number(pdf, picture->name, page->wishes);
    if (!shown->number || shown->number != number || shown->left != picture->left || shown->top != top) {
        show_picture(pdf);
        if (!number) return;
        shown->number = number;
        shown->left = picture->left;
        shown->top = top;
        shown->width = picture->width;
        shown->height = (int32_t)picture->parts * PRINT_ROW;
        shown->from = picture->top;
    }
    shown->until = picture->top + PRINT_ROW;
}
/* Passes on letters and shaded areas from the page to the file. */
static void page_run(void *context, const PrintRun *run) {
    const PageContext *page = context;
    put_run(page->pdf, run);
    if (page->wishes->must_stop) page->wishes->must_stop(); /* put_file() asks again. */
}
static void page_shade(void *context, const PrintShade *shade) { put_shade(((PageContext *)context)->pdf, shade); }

/* Writes the different bytes that wait, or the one that came several times. PDF Reference, 3.3.4, RunLengthDecode: a number up to 127
   comes before that many bytes and one more; 257 less how often comes before a byte that is repeated. */
static void flush_packed(Pdf *pdf) {
    int number;
    if (pdf->repeated > 1) {
        put_byte(pdf, 257 - pdf->repeated);
        put_byte(pdf, pdf->packed[0]);
    } else if (pdf->packed_count) {
        put_byte(pdf, pdf->packed_count - 1);
        for (number = 0; number < pdf->packed_count; ++number) put_byte(pdf, pdf->packed[number]);
    }
    pdf->packed_count = pdf->repeated = 0;
}

/* Packs a byte of a picture. */
static void pack_byte(Pdf *pdf, uint8_t byte) {
    if (pdf->repeated > 1) {
        if (byte == pdf->packed[0] && pdf->repeated < 128) { ++pdf->repeated; return; }
        flush_packed(pdf);
    } else if (pdf->packed_count > 1 && pdf->packed[pdf->packed_count - 1] == byte && pdf->packed[pdf->packed_count - 2] == byte) {
        pdf->packed_count -= 2; /* The third of the same: these begin something repeated. */
        flush_packed(pdf);
        pdf->packed[0] = byte;
        pdf->packed_count = 1;
        pdf->repeated = 3;
        return;
    } else if (pdf->packed_count == 128) flush_packed(pdf);
    pdf->packed[pdf->packed_count++] = byte;
    pdf->repeated = 1;
}

/* Finds a color in the picture's list, and adds it if there is room. Returns its number, or -1. */
static int color_number(Pdf *pdf, uint32_t color) {
    if (pdf->color_found < pdf->color_count && pdf->colors[pdf->color_found] == color) return pdf->color_found; /* Often the same as before. */
    for (pdf->color_found = 0; pdf->color_found < pdf->color_count; ++pdf->color_found)
        if (pdf->colors[pdf->color_found] == color) return pdf->color_found;
    if (pdf->color_count == MOST_COLORS) return -1;
    pdf->colors[pdf->color_count++] = color;
    return pdf->color_found;
}

/* Lists a picture's colors. Returns 0 if there are more than fit in a list. */
static int list_colors(Pdf *pdf, PictureImage *image) {
    const int width = picture_image_width(image), height = picture_image_height(image);
    int row, column;
    pdf->color_count = pdf->color_found = 0;
    for (row = 0; row < height; ++row) {
        const uint32_t *dots = picture_image_row(image, row);
        for (column = 0; dots && column < width; ++column) if (color_number(pdf, dots[column] & 0xFFFFFFul) < 0) return 0;
    }
    return 1;
}

/* Writes a picture's dots, as numbers in the list of colors or as the colors themselves. A damaged row stays white. */
static void put_dots(Pdf *pdf, PictureImage *image, int has_list, const PdfWishes *wishes) {
    const int width = picture_image_width(image), height = picture_image_height(image);
    int row, column;
    for (row = 0; row < height && !pdf->has_failed; ++row) {
        const uint32_t *dots = picture_image_row(image, row);
        if (wishes->must_stop && wishes->must_stop()) return;
        for (column = 0; column < width; ++column) {
            const uint32_t color = dots ? dots[column] & 0xFFFFFFul : 0xFFFFFFul;
            if (has_list) { pack_byte(pdf, (uint8_t)(dots ? color_number(pdf, color) : 0)); continue; }
            pack_byte(pdf, (uint8_t)(color >> 16));
            pack_byte(pdf, (uint8_t)(color >> 8));
            pack_byte(pdf, (uint8_t)color);
        }
    }
    flush_packed(pdf);
    put_byte(pdf, 128); /* The end. */
}

/* Writes a picture as an object, and its length as the next one. */
static void put_picture(Pdf *pdf, uint32_t object, const char *name, const PdfWishes *wishes) {
    PictureImage *image = wishes->find_picture(wishes->context, name, pdf->path, PATH_SIZE) ? picture_image_open(pdf->path) : NULL;
    int has_list = 1, number;
    uint32_t start;
    if (!image) pdf->has_failed = 1; /* It was there a moment ago. */
    else has_list = list_colors(pdf, image);
    begin_object(pdf, object);
    put_text(pdf, "<</Type/XObject/Subtype/Image/Width ");
    put_number(pdf, image ? picture_image_width(image) : 1);
    put_text(pdf, "/Height ");
    put_number(pdf, image ? picture_image_height(image) : 1);
    put_text(pdf, "/BitsPerComponent 8/Filter/RunLengthDecode/ColorSpace");
    if (has_list) {
        put_text(pdf, "[/Indexed/DeviceRGB ");
        put_number(pdf, pdf->color_count ? pdf->color_count - 1 : 0);
        put_byte(pdf, '<');
        for (number = 0; number < (pdf->color_count ? pdf->color_count : 1); ++number) {
            int shift;
            for (shift = 20; shift >= 0; shift -= 4) put_byte(pdf, "0123456789ABCDEF"[(pdf->color_count ? pdf->colors[number] : 0) >> shift & 15]);
        }
        put_text(pdf, ">]");
    } else put_text(pdf, "/DeviceRGB");
    put_text(pdf, "/Length ");
    put_reference(pdf, object + 1);
    put_text(pdf, ">>stream\n");
    start = place_now(pdf);
    if (image) put_dots(pdf, image, has_list, wishes);
    start = place_now(pdf) - start;
    put_text(pdf, "\nendstream");
    end_object(pdf);
    put_length(pdf, object + 1, start);
    picture_image_close(image);
}

/* ---- The file ---- */

typedef struct { const PageList *list; const PrintOutput *output; } PagePart;

void pdf_play_early(void *context) {
    const PagePart *part = context;
    page_list_play(part->list, part->output);
}

/* Writes a page: what is on it, and the objects that say so. */
static void put_page(Pdf *pdf, unsigned page, const PdfWishes *wishes) {
    const uint32_t object = FIRST_PAGE_OBJECT + (uint32_t)page * OBJECTS_FOR_PAGE;
    PageContext context;
    PrintOutput output;
    PageList list;
    PagePart part;
    int32_t width;
    uint32_t start;
    context.pdf = pdf;
    context.wishes = wishes;
    memset(&list, 0, sizeof list);
    memset(&output, 0, sizeof output);
    output.context = &context;
    output.run = page_run;
    output.shade = page_shade;
    output.picture = take_picture;
    print_paper(pdf->pages, page, &width, &pdf->page_height);
    begin_object(pdf, object);
    put_text(pdf, "<</Type/Page/Parent ");
    put_reference(pdf, PAGE_LIST);
    put_text(pdf, "/Resources ");
    put_reference(pdf, RESOURCES);
    put_text(pdf, "/MediaBox[0 0 ");
    put_hundredths(pdf, width * 5); /* In points: 20 twips each. */
    put_hundredths(pdf, pdf->page_height * 5);
    put_text(pdf, "]/Contents ");
    put_reference(pdf, object + 1);
    put_text(pdf, ">>");
    end_object(pdf);
    begin_object(pdf, object + 1);
    put_text(pdf, "<</Length ");
    put_reference(pdf, object + 2);
    put_text(pdf, ">>stream\n");
    start = place_now(pdf);
    pdf->is_text = 0;
    pdf->font = -1;
    pdf->shown.number = 0;
    put_text(pdf, ".05 0 0 .05 0 0 cm\n"); /* From here on in twips. */
    list.play_early = pdf_play_early;
    list.context = &part;
    part.list = &list;
    part.output = &output;
    page_list_record(&list, pdf->pages, page, 0, 0);
    if (list.has_failed) pdf->is_short_of_memory = 1;
    page_list_play(&list, &output);
    page_list_free(&list);
    show_picture(pdf);
    end_text(pdf);
    start = place_now(pdf) - start;
    put_text(pdf, "\nendstream");
    end_object(pdf);
    put_length(pdf, object + 2, start);
}

/* Writes the fonts that were used, each an object of its own. */
static void put_fonts(Pdf *pdf, uint32_t first_font) {
    static const char *const names[FONTS] = {"Courier", "Courier-Bold", "Courier-Oblique", "Courier-BoldOblique",
        "Helvetica", "Helvetica-Bold", "Helvetica-Oblique", "Helvetica-BoldOblique",
        "Times-Roman", "Times-Bold", "Times-Italic", "Times-BoldItalic", "Symbol"};
    int font;
    for (font = 0; font < FONTS; ++font) {
        if (!(pdf->used_fonts >> font & 1)) continue;
        begin_object(pdf, first_font++);
        put_text(pdf, "<</Type/Font/Subtype/Type1/BaseFont/");
        put_text(pdf, names[font]);
        if (font != SYMBOL_FONT) put_text(pdf, "/Encoding<</Type/Encoding/BaseEncoding/WinAnsiEncoding/Differences[129/dotlessi]>>");
        put_text(pdf, ">>");
        end_object(pdf);
    }
}

/* Writes what the pages share: the fonts and the pictures. */
static void put_resources(Pdf *pdf, uint32_t first_picture) {
    uint32_t font = first_picture + (uint32_t)pdf->picture_count * 2;
    size_t number;
    put_fonts(pdf, font);
    begin_object(pdf, RESOURCES);
    put_text(pdf, "<</ProcSet[/PDF/Text/ImageC/ImageI]/Font<<");
    for (number = 0; number < FONTS; ++number) {
        if (!(pdf->used_fonts >> number & 1)) continue;
        put_text(pdf, "\n/F");
        put_number(pdf, (int32_t)number);
        put_reference(pdf, font++);
    }
    put_text(pdf, ">>/XObject<<");
    for (number = 0; number < pdf->picture_count; ++number) {
        put_text(pdf, "/P");
        put_number(pdf, (int32_t)number + 1);
        put_reference(pdf, first_picture + (uint32_t)number * 2);
    }
    put_text(pdf, ">>>>");
    end_object(pdf);
}

/* Writes the list of pages, the file's title, and where to begin. */
static void put_catalog(Pdf *pdf, unsigned count, const char *title) {
    unsigned page;
    begin_object(pdf, PAGE_LIST);
    put_text(pdf, "<</Type/Pages/Count ");
    put_number(pdf, (int32_t)count);
    put_text(pdf, "/Kids[");
    for (page = 0; page < count; ++page) {
        put_reference(pdf, FIRST_PAGE_OBJECT + (uint32_t)page * OBJECTS_FOR_PAGE);
        if (page % 8 == 7) put_byte(pdf, '\n');
    }
    put_text(pdf, "]>>");
    end_object(pdf);
    begin_object(pdf, INFORMATION);
    put_text(pdf, "<</Producer(Electric Platen)/Title(");
    for (; *title; ++title) put_in_string(pdf, *title);
    put_text(pdf, ")>>");
    end_object(pdf);
    begin_object(pdf, CATALOG);
    put_text(pdf, "<</Type/Catalog/Pages ");
    put_reference(pdf, PAGE_LIST);
    put_text(pdf, ">>");
    end_object(pdf);
}

/* Writes where every object is, which a reader looks for at the end of the file. Each line there has 20 bytes. */
static void put_places(Pdf *pdf) {
    const uint32_t start = place_now(pdf);
    size_t number;
    put_text(pdf, "xref\n0 ");
    put_number(pdf, (int32_t)pdf->object_count + 1);
    put_text(pdf, "\n0000000000 65535 f \n");
    for (number = 0; number < pdf->object_count; ++number) {
        put_digits(pdf, pdf->places[number], 10);
        put_text(pdf, " 00000 n \n");
    }
    put_text(pdf, "trailer\n<</Size ");
    put_number(pdf, (int32_t)pdf->object_count + 1);
    put_text(pdf, "/Root ");
    put_reference(pdf, CATALOG);
    put_text(pdf, "/Info ");
    put_reference(pdf, INFORMATION);
    put_text(pdf, ">>\nstartxref\n");
    put_number(pdf, (int32_t)start);
    put_text(pdf, "\n%%EOF\n");
}

/* Writes the whole file. Returns 0 if the user gave up. */
static int put_file(Pdf *pdf, const PdfWishes *wishes) {
    int32_t width, height;
    uint32_t first_picture;
    unsigned page = 0;
    size_t number;
    put_text(pdf, "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n"); /* The second line shows that the file isn't plain text. */
    for (; !pdf->has_failed && !pdf->is_short_of_memory && print_paper(pdf->pages, page, &width, &height); ++page) {
        if (wishes->begin_page && wishes->begin_page(page + 1)) return 0;
        put_page(pdf, page, wishes);
        if (wishes->must_stop && wishes->must_stop()) return 0;
    }
    if (print_stopped(pdf->pages)) return 0;
    if (print_failed(pdf->pages)) pdf->is_short_of_memory = 1;
    if (pdf->has_failed || pdf->is_short_of_memory) return 1;
    if (wishes->begin_page && wishes->begin_page(page + 1)) return 0;
    first_picture = FIRST_PAGE_OBJECT + (uint32_t)page * OBJECTS_FOR_PAGE;
    for (number = 0; number < pdf->picture_count; ++number) {
        put_picture(pdf, first_picture + (uint32_t)number * 2, pdf->pictures[number].name, wishes);
        if (wishes->must_stop && wishes->must_stop()) return 0;
    }
    put_resources(pdf, first_picture);
    put_catalog(pdf, page, wishes->title);
    if (!pdf->is_short_of_memory) put_places(pdf);
    empty_buffer(pdf);
    return 1;
}

const char *pdf_write(PrintPages *pages, const char *path, const PdfWishes *wishes, int *was_stopped) {
    static const char cannot_write[] = "The PDF file couldn't be written. The disk may be full or protected.";
    static const char no_memory[] = "There isn't enough memory for that.";
    Pdf *pdf = memory_resize(NULL, sizeof *pdf);
    char *temporary = memory_resize(NULL, PATH_SIZE);
    const char *problem = NULL;
    *was_stopped = 0;
    if (!pdf || !temporary) { memory_free(pdf); memory_free(temporary); return no_memory; }
    memset(pdf, 0, sizeof *pdf);
    pdf->pages = pages;
    pdf->file = output_create_temporary(temporary, path);
    if (pdf->file < 0) problem = cannot_write;
    else {
        *was_stopped = !put_file(pdf, wishes);
        if (close(pdf->file)) pdf->has_failed = 1;
        if (pdf->has_failed) problem = cannot_write;
        else if (pdf->is_short_of_memory) problem = no_memory;
        if (!problem && !*was_stopped && !output_replace(temporary, path)) problem = cannot_write;
        if (problem || *was_stopped) remove(temporary);
    }
    memory_free(pdf->places);
    memory_free(pdf->pictures);
    memory_free(pdf);
    memory_free(temporary);
    return problem;
}
