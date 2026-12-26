#ifndef EP_DROP_LIST_H
#define EP_DROP_LIST_H
#include "dialog.h"
/* Find the next entry beginning with a letter, wrapping once. */
int drop_initial(const char *const *entries, int selected, uint32_t letter);
/* Choose into value (room for the longest entry or six bytes for typed input). Returns 1 for a choice, 0 for Escape, -1 on resize.
   DROP_STYLES as the field lets the user type a style's key instead.
   A validator permits typing a number, as in the C++ size and measurement lists. */
enum { DROP_STYLES = -1 };
int drop_list(int row, int column, int width, const char *const *entries, int selected,
              char *value, int field, int (*allowed)(int, const char *));
#endif
