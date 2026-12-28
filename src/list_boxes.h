#ifndef EP_LIST_BOXES_H
#define EP_LIST_BOXES_H
/* The boxes of Insert > Index Entry, Index, Heading and Table of Contents. Each does its work itself when OK is chosen and
 * returns an EDIT_ result, or EDIT_NOTHING for Cancel. `from` up to `to` is the selection, or both are the cursor. */
#include "dialog.h"
#include "entries.h"

/* Ask for the words of an index entry, and for the level of a heading. */
int index_entry_box(const Backdrop *backdrop, Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, uint32_t *moved);
int heading_box(const Backdrop *backdrop, Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to);
/* Only asks, and fills in `look`. 0 for Cancel, or if nothing is marked, which it says itself. */
int list_box(const Backdrop *backdrop, const Editor *editor, int kind, ListLook *look);
#endif
