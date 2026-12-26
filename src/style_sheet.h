#ifndef EP_STYLE_SHEET_H
#define EP_STYLE_SHEET_H
/* Word for DOS style sheets (.STY): named looks that documents refer to by number. A sheet is a small Word file of type 2,
   with one record of 32 bytes for each style. It is read whole, and never changed afterwards: an edit makes a new one, so
   undo can keep the one before. */
#include <stddef.h>
#include <stdint.h>

enum { STYLE_KEY = 2, STYLE_REMARK = 28, STYLE_CODES = 128, STYLE_NAME_ROOM = 24, STYLE_TEXT_ROOM = 400 };
enum { STYLE_OF_LETTERS, STYLE_OF_PARAGRAPHS, STYLE_OF_SECTIONS };
enum { NORMAL_STYLE = 30, FIRST_HEADING_STYLE = 88, LAST_HEADING_STYLE = 94, NORMAL_SECTION_STYLE = 105 };

typedef struct {
    uint8_t code;                    /* The number that documents store: 0 to 127. */
    char key[STYLE_KEY + 1];         /* The one or two letters typed to apply it, or empty. */
    uint8_t remark[STYLE_REMARK];    /* In the sheet's code page, */
    uint8_t remark_length;           /* without the blanks at its end. */
    uint16_t letters;                /* A number of LETTER_FORMATS: of letter and paragraph styles. */
    uint16_t layout;                 /* A number of PARAGRAPH_FORMATS, or for a section style of SECTION_FORMATS. */
} Style;

typedef struct {
    unsigned uses;                   /* How many hold it: see style_sheet_keep(). */
    int code_page;
    const char *cannot_save;         /* NULL, or what it has that isn't understood. Such a sheet can't be attached or saved. */
    uint8_t *details;                /* What its file's header and summary say, as style_sheet.c wants it, or NULL. */
    size_t details_length;
    int count;
    Style *styles;                   /* In the order of the file, in which Word lists them. */
} StyleSheet;

/* Each returns a new sheet with one use, or NULL and sets `problem` to a sentence for the user. */
StyleSheet *style_sheet_read(const char *path, const char **problem);
StyleSheet *style_sheet_empty(const char **problem);
StyleSheet *style_sheet_normal(const char **problem);  /* The built-in one: Normal, three headings, Title, Quote, List, Emphasis. */
/* A copy in which `style` replaces the one with its code, or is added at the end. With `style` NULL the style `code` is left out. */
StyleSheet *style_sheet_change(const StyleSheet *sheet, const Style *style, int code, const char **problem);
StyleSheet *style_sheet_keep(StyleSheet *sheet);       /* One use more. Returns it; NULL stays NULL. */
void style_sheet_release(StyleSheet *sheet);           /* One use less, and none frees it. NULL is allowed. */

/* Keeps an old file as .BAK (or .BK1 if it is a .BAK itself), and writes the new one completely before it takes its place.
   Returns 0 and sets `problem`, with the old file as it was. */
int style_sheet_write(const StyleSheet *sheet, const char *path, const char **problem);

const Style *style_find(const StyleSheet *sheet, int code);        /* NULL if the sheet hasn't got it, or is NULL. */
const Style *style_find_key(const StyleSheet *sheet, const char *key); /* Capitals and small letters are the same. */
int style_kind(int code);
int style_same(const Style *first, const Style *second);
/* Word's name for a number, such as "Heading 1", or empty for one not seen yet. */
void style_name(int code, char name[STYLE_NAME_ROOM]);
void style_remark(const StyleSheet *sheet, const Style *style, char *text, size_t room); /* In UTF-8. */
/* Such as "Paragraph: 12 pt, bold, centered, 24 pt after." */
void style_description(const Style *style, char text[STYLE_TEXT_ROOM]);
int style_plain(int code, Style *style);               /* A style that changes nothing yet. 0 without memory. */
int is_normal_sheet_name(const char *path);            /* 1 for NORMAL.STY in any folder. */
#endif
