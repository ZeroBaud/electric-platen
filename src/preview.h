#ifndef EP_PREVIEW_H
#define EP_PREVIEW_H
/* File > Print Preview: the pages as they will print, below each other. Nothing can be edited here. text_preview.c shows them on
 * any screen and graphic_preview.c on those that can show dots; preview.c has what both need. */
#include "print_pages.h"
#include "window_parts.h"

typedef struct {
    Window *window;
    PrintPages *pages;
    uint32_t *tops;        /* The rows of all papers before each page, and behind the last one: one more than there are pages. */
    size_t tops_room;
    unsigned count;        /* How many pages were counted. The rest are, while nothing else is to be done. */
    int is_counted;        /* 1 when that is all of them. */
    unsigned first_page;   /* The one with the cursor. */
    int32_t widest, highest; /* The largest paper in each direction, in twips. */
} Preview;

void preview_command(Window *window);
/* Counts pages until there are more than `wanted`, or all are known. With `may_stop` a key ends it earlier. */
void preview_count(Preview *preview, unsigned wanted, int may_stop);
void preview_count_all(Preview *preview);  /* Says so in the bottom row; a key ends it earlier. */
/* The row where a page begins, with some rows of `gap` between pages, and the page at a row. */
int32_t preview_top(const Preview *preview, unsigned page, int gap);
unsigned preview_page_at(const Preview *preview, int32_t row, int gap);
/* The title in the first row and the keys in the last. Pages count from 0 here. */
void preview_bars(const Preview *preview, unsigned page, const char *keys);
void preview_place(const Preview *preview, unsigned page, char *text); /* "Page 3 of 12", or "Page 3" until all are counted. */
int preview_close_clicked(const Preview *preview); /* 1 if the mouse was pressed on the title's x. */

void text_preview(Preview *preview, const char *reason); /* `reason` is why it isn't the other one, or NULL. */
/* Returns 0 if it can't show the pages, and why in `reason`. */
int graphic_preview(Preview *preview, const char **reason);
int graphic_try(const char *mode); /* Shows a test picture. 1 if the user says that it can be read. */
#endif
