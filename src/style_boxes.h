#ifndef EP_STYLE_BOXES_H
#define EP_STYLE_BOXES_H
/* The boxes that show and change styles. They change only the copy they are given; style_commands.c puts it in the sheet. */
#include "dialog.h"
#include "styles.h"

/* Lists the sheet's styles above a description of the chosen one. Begins at the style `code`. Returns the number of the
   chosen style, or -1 if the user left. */
int style_list_box(const Backdrop *backdrop, const char *title, const StyleSheet *sheet, int code);

/* Define Styles > Change: key, remark, and buttons for the letters, the paragraph or section with all their boxes, and
   "Cursor". `cursor_style` gives `style` the formatting where the cursor stands, and returns NULL or a problem to show.
   Returns 1 for OK, with the changes in `style`, or 0 with `style` as it was. */
int style_change_box(const Backdrop *backdrop, const StyleSheet *sheet, Style *style,
                     const char *(*cursor_style)(void *context, Style *style), void *context);
#endif
