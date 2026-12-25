#ifndef EP_PARAGRAPH_BOXES_H
#define EP_PARAGRAPH_BOXES_H
/* The boxes Format Tabs, Borders, Position, Header/Footer, Section and Margins. Each shows what the text between two
   places has and applies what was changed as one undo step. All return what edit.h says, EDIT_NOTHING if the user left. */
#include "edit.h"
#include "dialog.h"
int tabs_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to);
int borders_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to);
int position_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to);
int header_footer_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to);
int section_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to);
int margins_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to);
const char *problem_text(int problem); /* The C++ version's own words for a PROBLEM_ or EDIT_ failure. */
#endif
