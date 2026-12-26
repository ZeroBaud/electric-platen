#ifndef EP_FORMAT_BOX_H
#define EP_FORMAT_BOX_H
#include "edit.h"
#include "dialog.h"
/* Shows the present looks of the text between two places in a box and applies what the user changes, as one undo
   step: of the letters, or of the paragraphs. Returns what edit.h says about it, and EDIT_NOTHING only if the user left. */
int format_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, int paragraphs);
#endif
