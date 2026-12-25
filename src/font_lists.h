#ifndef EP_FONT_LISTS_H
#define EP_FONT_LISTS_H
/* The fonts and sizes to choose from, for Format > Character and for the lists of the ribbon, and Printer Setup. */
#include "dialog.h"
#include "edit.h"
#include "printer.h"

enum { FONT_LABEL_ROOM = PRINTER_NAME_ROOM };
typedef struct {
    const char *fonts[MOST_PRINTER_FONTS + 2]; /* Each list ends with NULL. */
    const char *sizes[16];
    char unknown[24], size_texts[15][24];
} FontLists;

void font_label(char *text, int number);                       /* Its name, or "Unknown font" and its number. */
void font_lists_fill(FontLists *lists, int font, int size);    /* Both lists have the present one too. */
int font_value(const char *text, int *number);                 /* The number of a label. 0 if it is none. */
int font_size_value(const char *text, int *half_points);       /* "12 pt" or "10.5". 0 if Word can't store it. */
void append_number(char *text, int number);

/* Drops the list of FONT_NUMBER or SIZE_HALF_POINTS from the ribbon's field, or where that would be. Returns an EDIT_ code. */
int font_list_run(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, int property, int row, int font_width);
/* File > Printer Setup. Returns 1 if another printer may have been chosen; `*message` is NULL or for the bottom line. */
int printer_box(const Backdrop *backdrop, const char **message);
#endif
