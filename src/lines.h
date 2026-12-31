#ifndef EP_LINES_H
#define EP_LINES_H
/* Breaks text into screen lines for Draft view, one at a time and without keeping them. A column is a tenth of an
 * inch and a row a sixth. Columns are counted from the page's left edge; each section has its own width. */
#include <time.h>
#include "document.h"

enum { SIDE_LEFT = 1, SIDE_RIGHT = 2, SIDE_ABOVE = 4, SIDE_BELOW = 8 }; /* As Word stores them. */
enum { BORDER_SINGLE, BORDER_BOLD, BORDER_DOUBLE, BORDER_SOLID };
enum { TAB_LEFT, TAB_CENTER, TAB_RIGHT, TAB_DECIMAL, TAB_BAR, MOST_TABS = 20 };
enum { NO_BREAK, PAGE_BREAK, SECTION_BREAK };
enum { KEEP_LINES = 1, KEEP_NEXT = 2 }; /* A paragraph stays on one page, or on the page where the next one starts. */

typedef struct { int column; uint8_t kind, leader; } ScreenTab; /* Leaders are numbered: none, dots, dashes, line. */

/* What a paragraph's format means on the screen, in columns and rows. */
typedef struct {
    int left, right, first;              /* The first line starts `first` columns from `left`. */
    int border_left, border_right;       /* The same distances for its frame, which a style sheet leaves alone. */
    int rows_before, rows_after, rows_between; /* Empty rows; the last after each line. */
    uint8_t alignment, border_kind, border_style, border_sides, shading, running, is_positioned, keeps;
    int tab_count;
    ScreenTab tabs[MOST_TABS];
} ParagraphShape;

typedef struct {
    uint32_t start, end; /* The bytes to show. */
    uint32_t next;       /* Where the next line starts, behind a paragraph's mark if that ends this one. */
    uint32_t stretch_from, stretch_to; /* The spaces in here are made wider to justify the line, */
    int stretch_each, stretch_more;    /* all by the one number, and the first few by one more. */
    int left_edge, right_edge;         /* Where text may stand. */
    int moved;           /* Columns that alignment moves the text to the right. */
    int page_width, page_height; /* Its section's columns, and the rows on a page. */
    uint16_t format;     /* Of its paragraph. */
    uint8_t last;        /* 1 if its paragraph ends with it. */
    uint8_t final;       /* 1 if there are no more lines in the document. */
    uint8_t break_kind;  /* Such a break has a line to itself. */
    uint8_t keeps;       /* KEEP_LINES if its paragraph starts here and must stay together, KEEP_NEXT if it ends here. */
    /* Rows above and below the text that belong to this line. */
    uint8_t has_notes_rule, has_border_above, has_border_below;
    uint8_t is_printed;                /* It breaks where the printer will, and can be longer than the page is wide. */
    uint8_t has_column_break;          /* In Layout view the text goes on in the next column. */
    int blank_above, blank_below, outside_below; /* The last are outside the paragraph's frame, */
    int outside_above;                 /* and so are the first few of `blank_above`. */
    uint16_t meets_above, meets_below; /* 1 + the format of the paragraph whose frame touches this one's upper or lower line, or 0. */
    int picture_rows, picture_width;   /* The box that stands for a picture, or 0. */
} TextLine;

enum { LONG_PAGES = 4 };
enum { CLOCK_DATE = 1, CLOCK_TIME = 2 };

/* How the letters from one place to another look on paper. */
typedef struct {
    uint32_t from, until; /* Text stretch; forgotten before each paragraph. */
    unsigned shown; /* Shown letter format whose properties are below. */
    uint8_t has_properties; /* Decoded properties survive paragraphs, but lines_begin clears them. */
    int font, half_points; /* Printer font and size. */
    uint8_t bold, italic, capitals, small_capitals, is_hidden; /* Decoded letter properties. */
} PaperLook;

/* Good until the document changes; then begin again. */
typedef struct {
    TextReader text;
    uint32_t expected;       /* The line that follows the one found last, */
    int is_same_paragraph;   /* if this is 1: that is in the same paragraph, */
    unsigned format;         /* with this format. */
    uint32_t section_from, section_until; /* The section found last, and its size. */
    int section_width, section_height;
    int tab_columns;         /* Between the usual tab stops. */
    unsigned page;           /* The number that a page's field shows, or 0 while lines are measured. */
    /* Where the pages 10, 100, 1000 and 10000 start, from the page count, or NULL: behind each of these places a page's
       number has one digit more. */
    const uint32_t *long_pages;
    int has_page_field;      /* 1 once a line with a page's number was found. */
    char field[20];          /* The value of the field asked for last. */
    /* How far footnotes are counted: all links before `note_link`, with so many notes in all and in the last section; */
    size_t note_link;
    unsigned note_order, note_found;
    uint32_t text_place;     /* and up to this place, all links before `text_link`, with so many notes' texts. */
    size_t text_link;
    unsigned text_count;
    int uses_screen_breaks;  /* 1 while Layout view asks for lines beside other text, which longer ones would cover. */
    int breaks_as_printed;   /* 1 if the paragraph found last is one whose lines can break as the printer will. */
    /* For print_pages.c: 1 if hidden text is left out. Then all columns are of `unit` twips each: 1 if letters have the
       printer's own widths, or else a screen's column. */
    int is_paper, unit;
    int hides_hidden;        /* Screen-only omission; never changes paper units or printer breaks. */
    int shows_hidden;        /* 1 in a paragraph with a picture, whose link is hidden text. */
    PaperLook look; /* Most recent stretch, reset before each paragraph. */
    PaperLook recent_looks[7]; /* Stretches of this paragraph and decoded formats until lines_begin. */
    unsigned next_look; /* Next earlier stretch to replace; reset with look. */
    uint8_t clock_fields;    /* CLOCK_ bits: the date or the time was asked for. */
    int layout_width;        /* In Layout view the columns that the next lines may take, and then `page` is their page. 0 in Draft. */
} LineBreaker;

enum { HIDDEN_PROGRESS_STEP = 4096 }; /* Only long omitted stretches need progress or keyboard polling. */
extern int (*lines_hidden_progress)(uint32_t place); /* Optional window callback; NULL outside the editor. */
extern int lines_hidden_cancelled; /* The window restores the visible view after an interrupted screen calculation. */
void lines_remember(LineBreaker *breaker); /* Clears and enables the Draft window cache. */
void lines_begin(LineBreaker *breaker, const Document *document); /* For the screen. */
void lines_begin_paper(LineBreaker *breaker, const Document *document, int unit); /* The same for print_pages.c. */
int widest_section(const Document *document); /* In columns. */
/* The columns of text of the section around a place, all side by side, but no more than widest_section(). */
int section_whole(const Document *document, uint32_t place);
/* The number of the section that starts behind a break and its columns of text. */
void section_behind(const Document *document, uint32_t place, unsigned *number, unsigned *columns);
/* How the section around a place starts, as Word stores it: 0 on the same page, else on a new one. */
unsigned section_start(const Document *document, uint32_t place);
unsigned section_number(const Document *document, uint32_t place); /* Of the section around a place, from 1. */
/* The stored settings of the section around a place. Returns where it ends, or 0xFFFFFFFF for the last one. */
uint32_t section_around(const Document *document, uint32_t place, const uint8_t **bytes, size_t *length);
int has_plain_page(const Document *document); /* 1 for a plain text, which stores no sections. */

TextLine line_from(LineBreaker *breaker, uint32_t start); /* `start` must be where a line starts. */
uint32_t line_containing(LineBreaker *breaker, uint32_t place); /* Where the line around a place starts. */
/* Where the line starts that is `count` lines before the one at `start`, or as many as there are. */
uint32_t lines_back(LineBreaker *breaker, uint32_t start, int count);
const ParagraphShape *paragraph_shape(LineBreaker *breaker, unsigned format); /* Good until the next line or shape. */

/* A line's rows are numbered: 0 has the text, or a picture's top; rows above it are below zero. */
enum { ROW_TEXT, ROW_BLANK, ROW_OUTSIDE, ROW_BORDER_ABOVE, ROW_BORDER_BELOW, ROW_NOTES_RULE, ROW_PICTURE };
int line_overflow(LineBreaker *breaker, const TextLine *line); /* How many columns it runs into the margin, or 0. */
int rows_above(const TextLine *line);
int rows_below(const TextLine *line);
int row_kind(const TextLine *line, int part);
/* Goes back by a number of rows, or as many as there are. */
void rows_back(LineBreaker *breaker, uint32_t *start, int *part, int count);

/* Goes through a line's letters and gives their columns. */
typedef struct {
    const TextLine *line;
    int plain;     /* The column without alignment. */
    int added;     /* What alignment adds. */
    int stretched; /* Spaces made wider until now. */
} LineWalk;
void walk_begin(LineWalk *walk, const TextLine *line);
#define WALK_COLUMN(walk) ((walk)->plain + (walk)->added)
/* Steps over the letter at `place`, and returns the column behind it. */
int walk_letter(LineBreaker *breaker, LineWalk *walk, uint32_t place, int letter);
/* Whether a letter stands for a value, such as the date; then that value, else NULL. Good until the next call. */
const char *field_value(LineBreaker *breaker, uint32_t place, int letter);

/* A paragraph that starts with a hidden .G. links to a picture. Sizes are thousandths of an inch. */
typedef struct {
    uint32_t name, sizes, end;   /* Places in the text. The link ends before `end`. */
    unsigned name_length;
    unsigned width_length, height_length; /* Of the sizes as they are written, which a semicolon parts. */
    long width, height;
} PictureLink;
int picture_link(LineBreaker *breaker, uint32_t paragraph, PictureLink *link); /* 0 if it is none. */
#endif
