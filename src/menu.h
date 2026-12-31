#ifndef EP_MENU_H
#define EP_MENU_H
#include <stdint.h>
/* The menu bar in row 0 and its pull-down menus, in the shape and order of Word 5.5. */
enum { COMMAND_NONE, COMMAND_SAVE, COMMAND_EXIT, COMMAND_UNDO, COMMAND_REDO, COMMAND_CHARACTER, COMMAND_PARAGRAPH,
       COMMAND_CUT, COMMAND_COPY, COMMAND_PASTE, COMMAND_SELECT_ALL, COMMAND_RULER, COMMAND_RIBBON, COMMAND_STATUS_BAR,
       COMMAND_NEW, COMMAND_OPEN, COMMAND_SAVE_AS, COMMAND_TABS, COMMAND_RULER_TABS, COMMAND_BORDERS, COMMAND_SECTION,
       COMMAND_MARGINS, COMMAND_HEADER_FOOTER, COMMAND_POSITION,
       COMMAND_PRINTED_BREAKS, COMMAND_FONT, COMMAND_FONT_SIZE, COMMAND_PRINTER_SETUP,
       COMMAND_DEFINE_STYLES, COMMAND_RECORD_STYLE, COMMAND_APPLY_STYLE, COMMAND_ATTACH_STYLES,
       COMMAND_BREAK, COMMAND_FOOTNOTE, COMMAND_INSERT_FILE, COMMAND_BOOKMARK, COMMAND_PAGE_NUMBERS, COMMAND_ANNOTATION, COMMAND_PICTURE,
       COMMAND_INDEX_ENTRY, COMMAND_INDEX, COMMAND_HEADING, COMMAND_CONTENTS,
       COMMAND_SEARCH, COMMAND_FIND_NEXT, COMMAND_REPLACE, COMMAND_PREFERENCES, COMMAND_ABOUT, COMMAND_KEYS, COMMAND_LAYOUT, COMMAND_PREVIEW, COMMAND_PDF, COMMAND_PRINT, COMMAND_GO_TO,
       COMMAND_WORD_COUNT, COMMAND_MANUAL, COMMAND_SPELLING, COMMANDS };
enum { OTHER_LABEL = 3 }; /* For menu_run(): usable, but the command does its opposite now and is called so. */

void menu_bar_draw(void); /* The row of titles, with no menu open. */
/* The menu a key opens: F10 or Alt alone selects the bar, Alt and a letter opens a menu. -1 for other keys. */
int menu_for_key(uint32_t key);
int menu_under_mouse(void); /* The menu whose title is there, or -1. */
/* Lets the user choose; draws over the document. `usable[command]` is 0 for nothing to do now, 1 for usable,
   or 2 for usable and switched on (shown with a mark). Unavailable commands show their reason.
   With KEY_MOUSE it begins at the title under the mouse.
   `redraw(context)` puts the document back when another menu opens. COMMAND_NONE if they left. */
int menu_run(uint32_t first_key, const int *usable, void (*redraw)(void *context), void *context);
#endif
