#ifndef EP_MENU_H
#define EP_MENU_H
#include <stdint.h>
/* The menu bar in row 0 and its pull-down menus, in the shape and order of Word 5.5. */
enum { COMMAND_NONE, COMMAND_SAVE, COMMAND_EXIT, COMMAND_UNDO, COMMAND_REDO, COMMAND_CHARACTER, COMMAND_PARAGRAPH,
       COMMAND_CUT, COMMAND_COPY, COMMAND_PASTE, COMMAND_SELECT_ALL, COMMANDS };

void menu_bar_draw(void);
/* The menu a key opens: F10 or Alt alone selects the bar, Alt and a letter opens a menu. -1 for other keys. */
int menu_for_key(uint32_t key);
/* Lets the user choose; draws over the document. `usable[command]` is 0 for one that has nothing to do now.
   `redraw(context)` puts the document back when another menu opens. COMMAND_NONE if they left. */
int menu_run(uint32_t first_key, const int *usable, void (*redraw)(void *context), void *context);
#endif
