#ifndef EP_LAYOUT_VIEW_H
#define EP_LAYOUT_VIEW_H
/* The Layout view of a window: sheets of paper with their columns side by side, on which the cursor moves. sheets.c works out
 * where everything stands; this draws the visible part and finds places on it. window.c calls these instead of its own
 * functions for Draft view while `window->layout` isn't NULL. */
#include "window_parts.h"

Sheets *layout_sheets(Window *window);    /* The pages of Layout view, for commands that count or find them. */
int layout_begin(Window *window);         /* Switches to Layout view. Returns 0 without memory. */
void layout_end(Window *window);
void layout_restart(Window *window);      /* After another document was put in the window. */
void layout_place(Window *window);        /* Works out where the text stands on the screen. */
void layout_forget_screen(Window *window); /* Everything must be drawn anew. */
void layout_edited(Window *window, uint32_t from, uint32_t behind, int is_typing);

/* Finds the cursor's row, which goes behind the rows of Draft view, and brings it into view unless the mouse moved the text. */
void layout_find_cursor(Window *window);
int layout_cursor_row(const Window *window); /* Of the screen, or -1 out of sight. */
int layout_shows_cursor_line(const Window *window); /* 0 if it is out of sight, or a header that stands elsewhere on the sheet. */
void layout_paint(Window *window);
void layout_paint_scroll_bar(Window *window);
void layout_paint_status(Window *window, int column);

/* The cursor keys, the scroll bar and the mouse. */
void layout_move_by_line(Window *window, int is_up);
void layout_move_by_screen(Window *window, int is_up);
void layout_scroll(Window *window, int rows);
void layout_scroll_to_thumb(Window *window, int thumb);
uint32_t layout_place_under_mouse(Window *window); /* The place in the text. */
int layout_overflow(Window *window);      /* How far the longest line known runs into the margin. */
int layout_is_counted(const Window *window); /* 1 if all sheets are known, and so what is on the screen is right. */
int layout_count(Window *window);         /* Lays out one more sheet. Returns 1 when all are known. */
#endif
