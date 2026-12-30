#ifndef EP_PRINT_PAGES_H
#define EP_PRINT_PAGES_H
/* The pages as they will be on paper, for any output to use: the preview draws them, a PDF file or a printer writes them.
 * Nothing here knows about printers' codes or screens. Places are in twips (1440 to an inch) from the paper's upper left corner.
 * A page isn't kept: its parts are handed over one at a time, as DOS has no room for more. */
#include "document.h"
#include "sheets.h"

enum { PRINT_CELL = 144, PRINT_ROW = 240 }; /* Twips of a typewriter's letter and of a line. */
enum { MOST_RUN_LETTERS = 160 };

/* How letters should look. An output that can't do something chooses its own stand-in. */
typedef struct {
    uint8_t bold, italic, strike;
    uint8_t underlines;    /* 0, 1 or 2. */
    int8_t baseline;       /* Raised above 0 or lowered below it, in half points. */
    uint8_t font;          /* Word's number for it; the printer's description names it. */
    uint8_t half_points;   /* The size. */
} PrintLook;

/* Letters side by side that look the same. Borders and rules are box-drawing characters. */
typedef struct {
    int32_t left, top;     /* The top is that of the line, PRINT_ROW high. */
    int32_t width;         /* From the first letter's left edge to the last one's right edge. */
    int advance;           /* From one letter to the next, or 0 if each has its font's own width. */
    const uint16_t *letters; /* In Unicode. Only good during the call, like everything handed over. */
    int count;
    PrintLook look;
} PrintRun;

typedef struct { int32_t left, top, width, height; unsigned percent; } PrintShade; /* A gray area behind the letters. */

/* One line's height of a picture, over the box that stands for it. An output that can't show it leaves the box. */
typedef struct {
    int32_t left, top, width;
    int part, parts;       /* Which slice of the whole picture this is, from 0 at the top. */
    const char *name;      /* As the document links to it. */
} PrintPicture;

/* What takes a page's parts. Any of the functions may be NULL. */
typedef struct {
    void *context;         /* Handed to each of the functions. */
    void (*run)(void *context, const PrintRun *run);             /* Letters that look alike, side by side. */
    void (*shade)(void *context, const PrintShade *shade);       /* A gray or black area, also a line of a frame. */
    void (*picture)(void *context, const PrintPicture *picture); /* One row of a picture's box. */
    int32_t from, until;   /* Only the lines that touch this part of the page, in twips. An `until` of 0 is the whole page. */
} PrintOutput;

typedef struct PrintPages PrintPages;
/* Lays the document out as it prints, without hidden text, in real letter widths if printer_breaks(1) has loaded any.
   It must stay unchanged until print_end(). NULL without memory. */
PrintPages *print_begin(const Document *document);
/* The same, but goes on from the pages that were kept, as far as they still hold; and keeps what is known for the next time. */
PrintPages *print_begin_kept(const Document *document, const KeptSheets *kept);
void print_keep(PrintPages *pages, KeptSheets *kept);
void print_end(PrintPages *pages);
/* From now on asks `must_stop` about once a line. After it returned 1, print_stopped() does too, and nothing more can be had.
   On DOS that function must always be in memory. */
void print_watch(PrintPages *pages, int (*must_stop)(void));
int print_stopped(const PrintPages *pages);
/* Finds one more page. Returns 1 when all are known. */
int print_count_on(PrintPages *pages);
unsigned print_known(const PrintPages *pages);  /* How many are known until now, */
int print_all_known(const PrintPages *pages);   /* and 1 if there are no more. */
int print_paper(PrintPages *pages, unsigned page, int32_t *width, int32_t *height); /* Counted from 0. 0 if there is no such page. */
void print_largest_paper(PrintPages *pages, int32_t *width, int32_t *height); /* Of all sections; needs no counting. */
/* 1 if the page that shows a place in the text is known, or all pages are. Otherwise finds one more. */
int print_reaches(PrintPages *pages, uint32_t place);
/* Hands over a page: all shades first, then all letters, then the pictures. 0 if there is no such page. */
int print_page(PrintPages *pages, unsigned page, const PrintOutput *output);
unsigned print_page_with(PrintPages *pages, uint32_t place); /* The page that shows a place in the text, from 0. */
int print_usual_letter(PrintPages *pages);      /* The usual width of a letter, from samples of the text. */
int print_failed(const PrintPages *pages);      /* 1 if there was too little memory. */
#endif
