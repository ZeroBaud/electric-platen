#ifndef EP_DROP_LIST_H
#define EP_DROP_LIST_H
#include "dialog.h"
/* Find the next entry beginning with a letter, wrapping once. */
int drop_initial(const char *const *entries, int selected, uint32_t letter);
/* Choose into value (room for the longest entry or six bytes for typed input). Returns 1 for a choice, 0 for Escape, -1 on resize.
   A validator permits typing a number, as in the C++ size and measurement lists. */
int drop_list(int row, int column, int width, const char *const *entries, int selected,
              char *value, int field, int (*allowed)(int, const char *));
#endif
